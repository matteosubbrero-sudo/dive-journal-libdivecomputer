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

#ifndef DIVE_NATIVE_DIVE_BRIDGE_H
#define DIVE_NATIVE_DIVE_BRIDGE_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct dive_bridge_t dive_bridge_t;

/* Status codes returned by dive_bridge_download(). */
enum {
	DIVE_BRIDGE_OK = 0,
	DIVE_BRIDGE_ERROR_UNSUPPORTED_MODEL = 1,
	DIVE_BRIDGE_ERROR_OPEN_FAILED = 2,
	DIVE_BRIDGE_ERROR_TIMEOUT = 3,
	DIVE_BRIDGE_ERROR_IO = 4,
	DIVE_BRIDGE_ERROR_PROTOCOL = 5,
	DIVE_BRIDGE_ERROR_CANCELLED = 6,
};

typedef void (*dive_bridge_write_cb) (int64_t user_tag, const uint8_t *data, int32_t length);
typedef int (*dive_bridge_dive_cb) (int64_t user_tag, const uint8_t *data, int32_t size, const uint8_t *fingerprint, int32_t fingerprint_size);
typedef void (*dive_bridge_progress_cb) (int64_t user_tag, uint32_t current, uint32_t maximum);
/* DC_EVENT_DEVINFO: model id reported by the device itself (may differ
 * from the one guessed from the BLE name), firmware and serial number. */
typedef void (*dive_bridge_devinfo_cb) (int64_t user_tag, uint32_t model, uint32_t firmware, uint32_t serial);

dive_bridge_t *
dive_bridge_create (void);

void
dive_bridge_destroy (dive_bridge_t *bridge);

/* Feed BLE notification bytes into the bridge (called from Dart / the
 * platform BLE plugin whenever new bytes arrive on the notify
 * characteristic). Thread-safe. */
void
dive_bridge_feed_incoming (dive_bridge_t *bridge, const uint8_t *data, int32_t length);

/* Tell the bridge the BLE link is gone (disconnect/error), so a pending
 * blocking call fails fast instead of waiting for the full timeout. */
void
dive_bridge_notify_disconnected (dive_bridge_t *bridge);

/* Registers the callback used whenever the bridge needs to send bytes out
 * over the BLE write characteristic; see ble_iostream.h for the exact
 * (asynchronous, non-blocking) contract this callback must follow. */
void
dive_bridge_set_write_callback (dive_bridge_t *bridge, dive_bridge_write_cb callback, int64_t user_tag);

/*
 * Blocking call: performs a full Shearwater Petrel-family download over
 * the BLE link already fed via dive_bridge_feed_incoming(). Must run on a
 * dedicated worker thread/isolate; it does not return until the download
 * completes, fails, or is cancelled.
 *
 * `model` is the libdivecomputer model id for the DC_FAMILY_SHEARWATER_PETREL
 * family (src/descriptor.c in libdivecomputer): 3=Petrel/Petrel 2, 4=Nerd,
 * 5=Perdix, 6=Perdix AI, 7=Nerd 2, 8=Teric, 9=Peregrine, 10=Petrel 3,
 * 11=Perdix 2, 12=Tern/Tern TX, 13=Peregrine TX, 14=Perdix 3.
 *
 * `fingerprint`/`fingerprint_size`: when non-NULL, passed to
 * dc_device_set_fingerprint() before enumerating dives, so libdivecomputer
 * stops on its own as soon as it reaches the already-known dive (dives are
 * enumerated newest-first) instead of re-reading the device's entire
 * history on every download. NULL/0 does a full download, as before.
 *
 * `on_dive` is invoked once per dive found on the device, synchronously,
 * from the calling thread. `on_progress` is invoked periodically during
 * the transfer of the current dive. Both may be NULL.
 *
 * On failure, `*out_error_message` receives a newly allocated technical
 * description of the failure (not meant to be shown to the user as-is);
 * the caller owns it and must free it with dive_bridge_free_string().
 */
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
	char **out_error_message);

/* Same as dive_bridge_download() for any libdivecomputer family
 * (dc_family_t; 0 = DC_FAMILY_SHEARWATER_PETREL), with the optional
 * DC_EVENT_DEVINFO callback. */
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
	char **out_error_message);

/* Also appends every libdivecomputer log line to this file (NULL or ""
 * stops it). Process-wide. */
void
dive_bridge_set_log_file (const char *path);

/* Requests cancellation of an in-progress dive_bridge_download() call. */
void
dive_bridge_cancel (dive_bridge_t *bridge);

void
dive_bridge_free_string (char *value);

#ifdef __cplusplus
}
#endif

#endif /* DIVE_NATIVE_DIVE_BRIDGE_H */
