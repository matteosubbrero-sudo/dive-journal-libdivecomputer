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

#ifndef DIVE_NATIVE_BLE_IOSTREAM_H
#define DIVE_NATIVE_BLE_IOSTREAM_H

#include <stddef.h>
#include <stdint.h>

#include <libdivecomputer/custom.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct ble_iostream_t ble_iostream_t;

/* Invoked (from any thread) whenever the bridge needs to send bytes out
 * over the BLE write characteristic. The Dart side registers this via a
 * NativeCallable.listener, which is safe to invoke from a non-Dart
 * thread. The actual GATT write happens asynchronously on the Dart side;
 * this function must not block. */
typedef void (*ble_iostream_write_cb) (int64_t user_tag, const uint8_t *data, int32_t length);

ble_iostream_t *
ble_iostream_create (void);

void
ble_iostream_destroy (ble_iostream_t *stream);

void
ble_iostream_set_write_callback (ble_iostream_t *stream, ble_iostream_write_cb callback, int64_t user_tag);

/* Called whenever a BLE notification with new bytes arrives. Thread-safe;
 * safe to call from the platform/BLE plugin thread. */
void
ble_iostream_push_incoming (ble_iostream_t *stream, const uint8_t *data, int32_t length);

/* Wakes up any pending read/poll so it fails fast instead of waiting for
 * the full timeout (e.g. the BLE link dropped, or the user cancelled). */
void
ble_iostream_mark_closed (ble_iostream_t *stream);

/* dc_custom_cbs_t-compatible callback table; pass the ble_iostream_t* as
 * the userdata to dc_custom_open(). */
extern const dc_custom_cbs_t ble_iostream_callbacks;

#ifdef __cplusplus
}
#endif

#endif /* DIVE_NATIVE_BLE_IOSTREAM_H */
