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

#include "dive_descriptor.h"

#include <stddef.h>
#include <string.h>

#include <libdivecomputer/common.h>
#include <libdivecomputer/iterator.h>

dc_descriptor_t *
dive_descriptor_lookup (unsigned int family, unsigned int model)
{
	if (family == 0)
		family = DC_FAMILY_SHEARWATER_PETREL;

	dc_iterator_t *iterator = NULL;
	if (dc_descriptor_iterator_new (&iterator, NULL) != DC_STATUS_SUCCESS)
		return NULL;

	dc_descriptor_t *match = NULL;
	dc_descriptor_t *descriptor = NULL;
	while (dc_iterator_next (iterator, &descriptor) == DC_STATUS_SUCCESS) {
		if (dc_descriptor_get_type (descriptor) == (dc_family_t) family &&
		    dc_descriptor_get_model (descriptor) == model) {
			match = descriptor;
			break;
		}
		dc_descriptor_free (descriptor);
	}

	dc_iterator_free (iterator);
	return match;
}

dc_descriptor_t *
dive_shearwater_descriptor (unsigned int model)
{
	return dive_descriptor_lookup (DC_FAMILY_SHEARWATER_PETREL, model);
}

static void
copy_text (char *out, int32_t size, const char *vendor, const char *product)
{
	if (out == NULL || size <= 0)
		return;
	out[0] = '\0';
	if (vendor != NULL && product != NULL) {
		size_t limit = (size_t) size;
		strncat (out, vendor, limit - 1);
		strncat (out, " ", limit - 1 - strlen (out));
		strncat (out, product, limit - 1 - strlen (out));
	}
}

int32_t
dive_descriptor_match_ble (const char *name, uint32_t *out_family, uint32_t *out_model, char *out_label, int32_t label_size)
{
	if (name == NULL || name[0] == '\0')
		return 0;

	dc_iterator_t *iterator = NULL;
	if (dc_descriptor_iterator_new (&iterator, NULL) != DC_STATUS_SUCCESS)
		return 0;

	int32_t found = 0;
	dc_descriptor_t *descriptor = NULL;
	while (dc_iterator_next (iterator, &descriptor) == DC_STATUS_SUCCESS) {
		if ((dc_descriptor_get_transports (descriptor) & DC_TRANSPORT_BLE) &&
		    dc_descriptor_filter (descriptor, DC_TRANSPORT_BLE, name)) {
			if (out_family)
				*out_family = (uint32_t) dc_descriptor_get_type (descriptor);
			if (out_model)
				*out_model = dc_descriptor_get_model (descriptor);
			copy_text (out_label, label_size,
				dc_descriptor_get_vendor (descriptor),
				dc_descriptor_get_product (descriptor));
			found = 1;
		}
		dc_descriptor_free (descriptor);
		if (found)
			break;
	}

	dc_iterator_free (iterator);
	return found;
}

int32_t
dive_descriptor_label (uint32_t family, uint32_t model, char *out_label, int32_t label_size)
{
	dc_descriptor_t *descriptor = dive_descriptor_lookup (family, model);
	if (descriptor == NULL)
		return 0;
	copy_text (out_label, label_size,
		dc_descriptor_get_vendor (descriptor),
		dc_descriptor_get_product (descriptor));
	dc_descriptor_free (descriptor);
	return 1;
}
