/*
 * Dive Journal: ponte tra libdivecomputer e il Bluetooth di Android.
 *
 * Copyright (C) 2026 Matteo Subbrero
 *
 * This library is free software; you can redistribute it and/or
 * modify it under the terms of the GNU Lesser General Public
 * License as published by the Free Software Foundation; either
 * version 2.1 of the License, or (at your option) any later version.
 *
 * This library is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 * Lesser General Public License for more details.
 *
 * You should have received a copy of the GNU Lesser General Public
 * License along with this library; if not, write to the Free Software
 * Foundation, Inc., 51 Franklin Street, Fifth Floor, Boston,
 * MA 02110-1301 USA
 */

#include "ble_iostream.h"

#include <pthread.h>
#include <stdlib.h>
#include <time.h>

/* Comfortably larger than a single Shearwater manifest/dive packet
 * (BLE_MTU_MAX in shearwater_common.c is 514 bytes); the consumer
 * (dc_custom_read) drains the buffer as part of the same request/response
 * protocol loop, so it never has to hold more than a couple of packets. */
#define BLE_IOSTREAM_CAPACITY (64 * 1024)

struct ble_iostream_t {
	pthread_mutex_t mutex;
	pthread_cond_t cond;
	uint8_t buffer[BLE_IOSTREAM_CAPACITY];
	size_t head;
	size_t length;
	int closed;
	int timeout_ms; /* -1 = infinite, 0 = non-blocking, >0 = milliseconds */

	ble_iostream_write_cb write_callback;
	int64_t user_tag;
};

ble_iostream_t *
ble_iostream_create (void)
{
	ble_iostream_t *stream = (ble_iostream_t *) calloc (1, sizeof (ble_iostream_t));
	if (stream == NULL)
		return NULL;

	pthread_mutex_init (&stream->mutex, NULL);
	pthread_cond_init (&stream->cond, NULL);
	stream->timeout_ms = -1;

	return stream;
}

void
ble_iostream_destroy (ble_iostream_t *stream)
{
	if (stream == NULL)
		return;

	pthread_mutex_destroy (&stream->mutex);
	pthread_cond_destroy (&stream->cond);
	free (stream);
}

void
ble_iostream_set_write_callback (ble_iostream_t *stream, ble_iostream_write_cb callback, int64_t user_tag)
{
	pthread_mutex_lock (&stream->mutex);
	stream->write_callback = callback;
	stream->user_tag = user_tag;
	pthread_mutex_unlock (&stream->mutex);
}

void
ble_iostream_push_incoming (ble_iostream_t *stream, const uint8_t *data, int32_t length)
{
	if (stream == NULL || length <= 0)
		return;

	pthread_mutex_lock (&stream->mutex);

	size_t available = BLE_IOSTREAM_CAPACITY - stream->length;
	size_t n = (size_t) length;
	if (n > available) {
		/* Overrun: drop the newest bytes rather than blocking the caller,
		 * which runs on the platform BLE callback thread. Sized well
		 * above what the protocol ever needs in flight, so this is not
		 * expected to trigger in practice. */
		n = available;
	}

	size_t tail = (stream->head + stream->length) % BLE_IOSTREAM_CAPACITY;
	for (size_t i = 0; i < n; i++) {
		stream->buffer[(tail + i) % BLE_IOSTREAM_CAPACITY] = data[i];
	}
	stream->length += n;

	pthread_cond_broadcast (&stream->cond);
	pthread_mutex_unlock (&stream->mutex);
}

void
ble_iostream_mark_closed (ble_iostream_t *stream)
{
	pthread_mutex_lock (&stream->mutex);
	stream->closed = 1;
	pthread_cond_broadcast (&stream->cond);
	pthread_mutex_unlock (&stream->mutex);
}

static void
deadline_from_timeout (struct timespec *deadline, int timeout_ms)
{
	clock_gettime (CLOCK_REALTIME, deadline);
	deadline->tv_sec += timeout_ms / 1000;
	deadline->tv_nsec += (long) (timeout_ms % 1000) * 1000000L;
	if (deadline->tv_nsec >= 1000000000L) {
		deadline->tv_nsec -= 1000000000L;
		deadline->tv_sec += 1;
	}
}

static dc_status_t
cb_set_timeout (void *userdata, int timeout)
{
	ble_iostream_t *stream = (ble_iostream_t *) userdata;
	pthread_mutex_lock (&stream->mutex);
	stream->timeout_ms = timeout;
	pthread_mutex_unlock (&stream->mutex);
	return DC_STATUS_SUCCESS;
}

static dc_status_t
cb_get_available (void *userdata, size_t *value)
{
	ble_iostream_t *stream = (ble_iostream_t *) userdata;
	pthread_mutex_lock (&stream->mutex);
	*value = stream->length;
	pthread_mutex_unlock (&stream->mutex);
	return DC_STATUS_SUCCESS;
}

static dc_status_t
cb_poll (void *userdata, int timeout)
{
	ble_iostream_t *stream = (ble_iostream_t *) userdata;

	pthread_mutex_lock (&stream->mutex);

	if (stream->length == 0 && !stream->closed) {
		if (timeout < 0) {
			while (stream->length == 0 && !stream->closed) {
				pthread_cond_wait (&stream->cond, &stream->mutex);
			}
		} else if (timeout > 0) {
			struct timespec deadline;
			deadline_from_timeout (&deadline, timeout);
			while (stream->length == 0 && !stream->closed) {
				if (pthread_cond_timedwait (&stream->cond, &stream->mutex, &deadline) != 0) {
					break;
				}
			}
		}
	}

	dc_status_t status = DC_STATUS_SUCCESS;
	if (stream->length == 0) {
		status = stream->closed ? DC_STATUS_IO : DC_STATUS_TIMEOUT;
	}

	pthread_mutex_unlock (&stream->mutex);
	return status;
}

/* BLE is packet/datagram-oriented, not a continuous byte stream: each
 * notification is one already-delimited chunk. libdivecomputer's BLE
 * paths (see shearwater_common_slip_read) call read() with a large
 * `size` meaning "give me whatever is currently queued, up to this
 * many bytes", and process the SLIP framing across as many such calls
 * as needed. So, unlike a serial port, this must NOT block until `size`
 * bytes accumulate: it returns as soon as at least one byte is
 * available (or immediately if data is already buffered), waiting only
 * while the buffer is empty. */
static dc_status_t
cb_read (void *userdata, void *data, size_t size, size_t *actual)
{
	ble_iostream_t *stream = (ble_iostream_t *) userdata;
	uint8_t *out = (uint8_t *) data;

	pthread_mutex_lock (&stream->mutex);

	int timeout_ms = stream->timeout_ms;

	dc_status_t status = DC_STATUS_SUCCESS;
	if (stream->length == 0 && !stream->closed) {
		if (timeout_ms < 0) {
			while (stream->length == 0 && !stream->closed) {
				pthread_cond_wait (&stream->cond, &stream->mutex);
			}
		} else if (timeout_ms == 0) {
			status = DC_STATUS_TIMEOUT;
			goto out;
		} else {
			struct timespec deadline;
			deadline_from_timeout (&deadline, timeout_ms);
			while (stream->length == 0 && !stream->closed) {
				if (pthread_cond_timedwait (&stream->cond, &stream->mutex, &deadline) != 0) {
					status = DC_STATUS_TIMEOUT;
					goto out;
				}
			}
		}
	}

	if (stream->length == 0 && stream->closed) {
		status = DC_STATUS_IO;
		goto out;
	}

	{
		size_t chunk = size;
		if (chunk > stream->length) {
			chunk = stream->length;
		}
		for (size_t i = 0; i < chunk; i++) {
			out[i] = stream->buffer[(stream->head + i) % BLE_IOSTREAM_CAPACITY];
		}
		stream->head = (stream->head + chunk) % BLE_IOSTREAM_CAPACITY;
		stream->length -= chunk;

		if (actual)
			*actual = chunk;
		pthread_mutex_unlock (&stream->mutex);
		return DC_STATUS_SUCCESS;
	}

out:
	if (actual)
		*actual = 0;
	pthread_mutex_unlock (&stream->mutex);
	return status;
}

static dc_status_t
cb_write (void *userdata, const void *data, size_t size, size_t *actual)
{
	ble_iostream_t *stream = (ble_iostream_t *) userdata;

	pthread_mutex_lock (&stream->mutex);
	ble_iostream_write_cb callback = stream->write_callback;
	int64_t user_tag = stream->user_tag;
	pthread_mutex_unlock (&stream->mutex);

	if (callback == NULL) {
		return DC_STATUS_IO;
	}

	/* The GATT write itself happens asynchronously on the Dart side; the
	 * Shearwater protocol acknowledges at the application level via the
	 * subsequent read, not via a synchronous transport-level ack, so it
	 * is safe to report the full size as written immediately. */
	callback (user_tag, (const uint8_t *) data, (int32_t) size);

	if (actual)
		*actual = size;

	return DC_STATUS_SUCCESS;
}

static dc_status_t
cb_sleep (void *userdata, unsigned int milliseconds)
{
	(void) userdata;
	struct timespec ts;
	ts.tv_sec = milliseconds / 1000;
	ts.tv_nsec = (long) (milliseconds % 1000) * 1000000L;
	nanosleep (&ts, NULL);
	return DC_STATUS_SUCCESS;
}

static dc_status_t
cb_close (void *userdata)
{
	ble_iostream_mark_closed ((ble_iostream_t *) userdata);
	return DC_STATUS_SUCCESS;
}

const dc_custom_cbs_t ble_iostream_callbacks = {
	.set_timeout = cb_set_timeout,
	.set_break = NULL,
	.set_dtr = NULL,
	.set_rts = NULL,
	.get_lines = NULL,
	.get_available = cb_get_available,
	.configure = NULL,
	.poll = cb_poll,
	.read = cb_read,
	.write = cb_write,
	.ioctl = NULL,
	.flush = NULL,
	.purge = NULL,
	.sleep = cb_sleep,
	.close = cb_close,
};
