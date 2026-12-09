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

#ifndef DIVE_NATIVE_DIVE_DESCRIPTOR_H
#define DIVE_NATIVE_DIVE_DESCRIPTOR_H

#include <stdint.h>

#include <libdivecomputer/descriptor.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Looks up the dc_descriptor_t for a libdivecomputer family (dc_family_t)
 * and model id. family 0 means DC_FAMILY_SHEARWATER_PETREL, the only
 * family supported before other brands were added (2026-10-16). Returns
 * NULL if not found; the caller owns the result (dc_descriptor_free). */
dc_descriptor_t *
dive_descriptor_lookup (unsigned int family, unsigned int model);

/* Shortcut for DC_FAMILY_SHEARWATER_PETREL. */
dc_descriptor_t *
dive_shearwater_descriptor (unsigned int model);

/* Finds the first descriptor that supports BLE and whose libdivecomputer
 * name filter accepts the advertised BLE name (e.g. "RATIO-1234",
 * "Freedom 4"). Returns 1 and fills family, model and "Vendor Product"
 * (label, NUL-terminated, truncated to label_size) if found, 0 otherwise.
 * Several models may share one filter (e.g. all BLE iX3M): the model is
 * only a starting point, the real one comes from DC_EVENT_DEVINFO. */
int32_t
dive_descriptor_match_ble (const char *name, uint32_t *out_family, uint32_t *out_model, char *out_label, int32_t label_size);

/* "Vendor Product" for a family/model; 1 if found. */
int32_t
dive_descriptor_label (uint32_t family, uint32_t model, char *out_label, int32_t label_size);

#ifdef __cplusplus
}
#endif

#endif /* DIVE_NATIVE_DIVE_DESCRIPTOR_H */
