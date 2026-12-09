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

#include "dive_bridge.h"
#include "ble_iostream.h"
#include "dive_descriptor.h"

#include <libdivecomputer/context.h>
#include <libdivecomputer/custom.h>
#include <libdivecomputer/descriptor.h>
#include <libdivecomputer/device.h>

#include <android/log.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

struct dive_bridge_t {
	ble_iostream_t *stream;
	dc_context_t *context;
	atomic_int cancelled;
};

static const char *
loglevel_name (dc_loglevel_t loglevel)
{
	switch (loglevel) {
		case DC_LOGLEVEL_ERROR: return "ERROR";
		case DC_LOGLEVEL_WARNING: return "WARNING";
		case DC_LOGLEVEL_INFO: return "INFO";
		case DC_LOGLEVEL_DEBUG: return "DEBUG";
		default: return "?";
	}
}

/* Copia del log di libdivecomputer su file (diagnostica dei computer
 * nuovi): il logcat si perde, il file resta nella cartella dell'app e si
 * recupera con adb run-as. NULL = solo logcat. */
static FILE *log_file = NULL;
static pthread_mutex_t log_mutex = PTHREAD_MUTEX_INITIALIZER;

void
dive_bridge_set_log_file (const char *path)
{
	pthread_mutex_lock (&log_mutex);
	if (log_file != NULL) {
		fclose (log_file);
		log_file = NULL;
	}
	if (path != NULL && path[0] != '\0')
		log_file = fopen (path, "a");
	pthread_mutex_unlock (&log_mutex);
}

static void
dive_bridge_log (dc_context_t *context, dc_loglevel_t loglevel, const char *file, unsigned int line, const char *function, const char *message, void *userdata)
{
	(void) context;
	(void) userdata;
	__android_log_print (ANDROID_LOG_INFO, "dive_native", "[%s] %s:%u %s(): %s",
		loglevel_name (loglevel), file, line, function, message);

	pthread_mutex_lock (&log_mutex);
	if (log_file != NULL) {
		fprintf (log_file, "[%s] %s:%u %s(): %s\n", loglevel_name (loglevel), file, line, function, message);
		fflush (log_file);
	}
	pthread_mutex_unlock (&log_mutex);
}

dive_bridge_t *
dive_bridge_create (void)
{
	dive_bridge_t *bridge = (dive_bridge_t *) calloc (1, sizeof (dive_bridge_t));
	if (bridge == NULL)
		return NULL;

	bridge->stream = ble_iostream_create ();
	if (bridge->stream == NULL) {
		free (bridge);
		return NULL;
	}

	dc_context_new (&bridge->context);
	dc_context_set_loglevel (bridge->context, DC_LOGLEVEL_ALL);
	dc_context_set_logfunc (bridge->context, dive_bridge_log, NULL);
	atomic_init (&bridge->cancelled, 0);

	return bridge;
}

void
dive_bridge_destroy (dive_bridge_t *bridge)
{
	if (bridge == NULL)
		return;

	if (bridge->context)
		dc_context_free (bridge->context);
	ble_iostream_destroy (bridge->stream);
	free (bridge);
}

void
dive_bridge_feed_incoming (dive_bridge_t *bridge, const uint8_t *data, int32_t length)
{
	if (bridge == NULL)
		return;
	ble_iostream_push_incoming (bridge->stream, data, length);
}

void
dive_bridge_notify_disconnected (dive_bridge_t *bridge)
{
	if (bridge == NULL)
		return;
	ble_iostream_mark_closed (bridge->stream);
}

void
dive_bridge_set_write_callback (dive_bridge_t *bridge, dive_bridge_write_cb callback, int64_t user_tag)
{
	if (bridge == NULL)
		return;
	ble_iostream_set_write_callback (bridge->stream, (ble_iostream_write_cb) callback, user_tag);
}

void
dive_bridge_cancel (dive_bridge_t *bridge)
{
	if (bridge == NULL)
		return;
	atomic_store (&bridge->cancelled, 1);
	ble_iostream_mark_closed (bridge->stream);
}

void
dive_bridge_free_string (char *value)
{
	free (value);
}

static char *
dive_bridge_strdup (const char *text)
{
	if (text == NULL)
		text = "";
	size_t len = strlen (text) + 1;
	char *copy = (char *) malloc (len);
	if (copy != NULL)
		memcpy (copy, text, len);
	return copy;
}

static int
cancel_callback (void *userdata)
{
	dive_bridge_t *bridge = (dive_bridge_t *) userdata;
	return atomic_load (&bridge->cancelled);
}

typedef struct {
	dive_bridge_progress_cb callback;
	dive_bridge_devinfo_cb devinfo_callback;
	int64_t user_tag;
} event_context_t;

static void
event_callback (dc_device_t *device, dc_event_type_t event, const void *data, void *userdata)
{
	(void) device;
	event_context_t *ctx = (event_context_t *) userdata;

	if (event == DC_EVENT_PROGRESS && ctx->callback != NULL) {
		const dc_event_progress_t *progress = (const dc_event_progress_t *) data;
		ctx->callback (ctx->user_tag, progress->current, progress->maximum);
	} else if (event == DC_EVENT_DEVINFO && ctx->devinfo_callback != NULL) {
		const dc_event_devinfo_t *devinfo = (const dc_event_devinfo_t *) data;
		ctx->devinfo_callback (ctx->user_tag, devinfo->model, devinfo->firmware, devinfo->serial);
	}
}

typedef struct {
	dive_bridge_dive_cb callback;
	int64_t user_tag;
} dive_context_t;

static int
dive_callback (const unsigned char *data, unsigned int size, const unsigned char *fingerprint, unsigned int fsize, void *userdata)
{
	dive_context_t *ctx = (dive_context_t *) userdata;

	if (ctx->callback == NULL)
		return 1;

	return ctx->callback (ctx->user_tag, data, (int32_t) size, fingerprint, (int32_t) fsize);
}

static int32_t
map_status (dc_status_t status)
{
	switch (status) {
		case DC_STATUS_SUCCESS:
		case DC_STATUS_DONE:
			return DIVE_BRIDGE_OK;
		case DC_STATUS_TIMEOUT:
			return DIVE_BRIDGE_ERROR_TIMEOUT;
		case DC_STATUS_CANCELLED:
			return DIVE_BRIDGE_ERROR_CANCELLED;
		case DC_STATUS_PROTOCOL:
		case DC_STATUS_DATAFORMAT:
			return DIVE_BRIDGE_ERROR_PROTOCOL;
		default:
			return DIVE_BRIDGE_ERROR_IO;
	}
}

int32_t
dive_bridge_download (
	dive_bridge_t *bridge,
	uint32_t model,
	int32_t timeout_ms,
	const uint8_t *fingerprint,
	int32_t fingerprint_size,
	dive_bridge_dive_cb on_dive,
	dive_bridge_progress_cb on_progress,
	int64_t user_tag,
	char **out_error_message)
{
	return dive_bridge_download2 (bridge, 0, model, timeout_ms, fingerprint, fingerprint_size,
		on_dive, on_progress, NULL, user_tag, out_error_message);
}

int32_t
dive_bridge_download2 (
	dive_bridge_t *bridge,
	uint32_t family,
	uint32_t model,
	int32_t timeout_ms,
	const uint8_t *fingerprint,
	int32_t fingerprint_size,
	dive_bridge_dive_cb on_dive,
	dive_bridge_progress_cb on_progress,
	dive_bridge_devinfo_cb on_devinfo,
	int64_t user_tag,
	char **out_error_message)
{
	if (bridge == NULL) {
		if (out_error_message)
			*out_error_message = dive_bridge_strdup ("Bridge not initialized.");
		return DIVE_BRIDGE_ERROR_IO;
	}

	atomic_store (&bridge->cancelled, 0);

	dc_descriptor_t *descriptor = dive_descriptor_lookup (family, model);
	if (descriptor == NULL) {
		if (out_error_message)
			*out_error_message = dive_bridge_strdup ("Unrecognized dive computer family/model.");
		return DIVE_BRIDGE_ERROR_UNSUPPORTED_MODEL;
	}

	dc_iostream_t *iostream = NULL;
	dc_status_t status = dc_custom_open (&iostream, bridge->context, DC_TRANSPORT_BLE, &ble_iostream_callbacks, bridge->stream);
	if (status != DC_STATUS_SUCCESS) {
		dc_descriptor_free (descriptor);
		if (out_error_message)
			*out_error_message = dive_bridge_strdup ("Failed to initialize the custom BLE iostream.");
		return DIVE_BRIDGE_ERROR_IO;
	}

	dc_iostream_set_timeout (iostream, timeout_ms);

	dc_device_t *device = NULL;
	status = dc_device_open (&device, bridge->context, descriptor, iostream);
	dc_descriptor_free (descriptor);

	if (status != DC_STATUS_SUCCESS) {
		dc_iostream_close (iostream);
		if (out_error_message) {
			char buffer[96];
			snprintf (buffer, sizeof (buffer), "dc_device_open failed (status %d).", (int) status);
			*out_error_message = dive_bridge_strdup (buffer);
		}
		return status == DC_STATUS_TIMEOUT ? DIVE_BRIDGE_ERROR_TIMEOUT : DIVE_BRIDGE_ERROR_OPEN_FAILED;
	}

	dc_device_set_cancel (device, cancel_callback, bridge);

	if (fingerprint != NULL && fingerprint_size > 0) {
		dc_device_set_fingerprint (device, fingerprint, (unsigned int) fingerprint_size);
	}

	event_context_t event_ctx = { .callback = on_progress, .devinfo_callback = on_devinfo, .user_tag = user_tag };
	dc_device_set_events (device, DC_EVENT_PROGRESS | DC_EVENT_DEVINFO, event_callback, &event_ctx);

	dive_context_t dive_ctx = { .callback = on_dive, .user_tag = user_tag };
	status = dc_device_foreach (device, dive_callback, &dive_ctx);

	dc_device_close (device);
	dc_iostream_close (iostream);

	if (status != DC_STATUS_SUCCESS) {
		if (out_error_message) {
			char buffer[96];
			snprintf (buffer, sizeof (buffer), "dc_device_foreach failed (status %d).", (int) status);
			*out_error_message = dive_bridge_strdup (buffer);
		}

		if (atomic_load (&bridge->cancelled))
			return DIVE_BRIDGE_ERROR_CANCELLED;

		return map_status (status);
	}

	return DIVE_BRIDGE_OK;
}
