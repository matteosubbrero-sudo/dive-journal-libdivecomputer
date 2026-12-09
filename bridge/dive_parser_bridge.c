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

#include "dive_parser_bridge.h"
#include "dive_descriptor.h"

#include <libdivecomputer/context.h>
#include <libdivecomputer/parser.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static char *
dive_parser_strdup (const char *text)
{
	if (text == NULL)
		text = "";
	size_t len = strlen (text) + 1;
	char *copy = (char *) malloc (len);
	if (copy != NULL)
		memcpy (copy, text, len);
	return copy;
}

typedef struct {
	dive_parser_sample_cb callback;
	void *userdata;
	uint32_t current_time_ms;
} sample_context_t;

static void
sample_callback (dc_sample_type_t type, const dc_sample_value_t *value, void *userdata)
{
	sample_context_t *ctx = (sample_context_t *) userdata;

	switch (type) {
	case DC_SAMPLE_TIME:
		ctx->current_time_ms = value->time;
		if (ctx->callback)
			ctx->callback (ctx->userdata, ctx->current_time_ms, (int32_t) type, 0.0, -1);
		break;
	case DC_SAMPLE_DEPTH:
		if (ctx->callback)
			ctx->callback (ctx->userdata, ctx->current_time_ms, (int32_t) type, value->depth, -1);
		break;
	case DC_SAMPLE_TEMPERATURE:
		if (ctx->callback)
			ctx->callback (ctx->userdata, ctx->current_time_ms, (int32_t) type, value->temperature, -1);
		break;
	case DC_SAMPLE_SETPOINT:
		if (ctx->callback)
			ctx->callback (ctx->userdata, ctx->current_time_ms, (int32_t) type, value->setpoint, -1);
		break;
	case DC_SAMPLE_PPO2:
		if (ctx->callback) {
			int32_t sensor = value->ppo2.sensor == DC_SENSOR_NONE ? -1 : (int32_t) value->ppo2.sensor;
			ctx->callback (ctx->userdata, ctx->current_time_ms, (int32_t) type, value->ppo2.value, sensor);
		}
		break;
	case DC_SAMPLE_CNS:
		if (ctx->callback)
			ctx->callback (ctx->userdata, ctx->current_time_ms, (int32_t) type, value->cns, -1);
		break;
	case DC_SAMPLE_GASMIX:
		if (ctx->callback)
			ctx->callback (ctx->userdata, ctx->current_time_ms, (int32_t) type, 0.0, (int32_t) value->gasmix);
		break;
	case DC_SAMPLE_DECO:
		/* See DIVE_PARSER_SAMPLE_DECO_TIME / _TTS in the header: three
		 * callbacks for one deco reading, so the FFI signature stays the
		 * same. */
		if (ctx->callback) {
			ctx->callback (ctx->userdata, ctx->current_time_ms, (int32_t) type, value->deco.depth, (int32_t) value->deco.type);
			ctx->callback (ctx->userdata, ctx->current_time_ms, DIVE_PARSER_SAMPLE_DECO_TIME, 0.0, (int32_t) value->deco.time);
			ctx->callback (ctx->userdata, ctx->current_time_ms, DIVE_PARSER_SAMPLE_DECO_TTS, 0.0, (int32_t) value->deco.tts);
		}
		break;
	default:
		/* event/rbt/heartbeat/bearing/vendor/pressure/location: not
		 * needed by the current normalization scope. */
		break;
	}
}

int32_t
dive_parser_parse (
	uint32_t model,
	const uint8_t *data,
	int64_t size,
	int64_t *out_datetime_epoch_ms,
	double *out_max_depth_m,
	uint32_t *out_dive_time_s,
	int32_t *out_divemode_type,
	int32_t *out_decomodel_type,
	int32_t *out_gf_low,
	int32_t *out_gf_high,
	dive_parser_gasmix_cb on_gasmix,
	dive_parser_tank_cb on_tank,
	dive_parser_sample_cb on_sample,
	void *userdata,
	char **out_error_message)
{
	return dive_parser_parse2 (0, model, data, size, out_datetime_epoch_ms, out_max_depth_m,
		out_dive_time_s, out_divemode_type, out_decomodel_type, out_gf_low, out_gf_high,
		on_gasmix, on_tank, on_sample, userdata, out_error_message);
}

int32_t
dive_parser_parse2 (
	uint32_t family,
	uint32_t model,
	const uint8_t *data,
	int64_t size,
	int64_t *out_datetime_epoch_ms,
	double *out_max_depth_m,
	uint32_t *out_dive_time_s,
	int32_t *out_divemode_type,
	int32_t *out_decomodel_type,
	int32_t *out_gf_low,
	int32_t *out_gf_high,
	dive_parser_gasmix_cb on_gasmix,
	dive_parser_tank_cb on_tank,
	dive_parser_sample_cb on_sample,
	void *userdata,
	char **out_error_message)
{
	if (out_divemode_type) *out_divemode_type = -1;
	if (out_decomodel_type) *out_decomodel_type = -1;
	if (out_gf_low) *out_gf_low = -1;
	if (out_gf_high) *out_gf_high = -1;

	dc_descriptor_t *descriptor = dive_descriptor_lookup (family, model);
	if (descriptor == NULL) {
		if (out_error_message)
			*out_error_message = dive_parser_strdup ("Unrecognized dive computer family/model.");
		return DIVE_PARSER_ERROR_UNSUPPORTED_MODEL;
	}

	dc_context_t *context = NULL;
	dc_context_new (&context);

	dc_parser_t *parser = NULL;
	dc_status_t status = dc_parser_new2 (&parser, context, descriptor, data, (size_t) size);
	dc_descriptor_free (descriptor);

	if (status != DC_STATUS_SUCCESS) {
		dc_context_free (context);
		if (out_error_message) {
			char buffer[96];
			snprintf (buffer, sizeof (buffer), "dc_parser_new2 failed (status %d).", (int) status);
			*out_error_message = dive_parser_strdup (buffer);
		}
		return DIVE_PARSER_ERROR_OPEN_FAILED;
	}

	dc_datetime_t datetime;
	if (dc_parser_get_datetime (parser, &datetime) == DC_STATUS_SUCCESS) {
		if (out_datetime_epoch_ms)
			*out_datetime_epoch_ms = (int64_t) dc_datetime_mktime (&datetime) * 1000;
	} else if (out_datetime_epoch_ms) {
		*out_datetime_epoch_ms = 0;
	}

	unsigned int divetime = 0;
	if (dc_parser_get_field (parser, DC_FIELD_DIVETIME, 0, &divetime) == DC_STATUS_SUCCESS && out_dive_time_s) {
		*out_dive_time_s = divetime;
	}

	dc_divemode_t divemode = 0;
	if (dc_parser_get_field (parser, DC_FIELD_DIVEMODE, 0, &divemode) == DC_STATUS_SUCCESS && out_divemode_type) {
		*out_divemode_type = (int32_t) divemode;
	}

	double maxdepth = 0.0;
	if (dc_parser_get_field (parser, DC_FIELD_MAXDEPTH, 0, &maxdepth) == DC_STATUS_SUCCESS && out_max_depth_m) {
		*out_max_depth_m = maxdepth;
	}

	dc_decomodel_t decomodel;
	if (dc_parser_get_field (parser, DC_FIELD_DECOMODEL, 0, &decomodel) == DC_STATUS_SUCCESS) {
		if (out_decomodel_type)
			*out_decomodel_type = (int32_t) decomodel.type;
		if (decomodel.type == DC_DECOMODEL_BUHLMANN) {
			if (out_gf_low)
				*out_gf_low = (int32_t) decomodel.params.gf.low;
			if (out_gf_high)
				*out_gf_high = (int32_t) decomodel.params.gf.high;
		}
	}

	unsigned int gasmix_count = 0;
	if (dc_parser_get_field (parser, DC_FIELD_GASMIX_COUNT, 0, &gasmix_count) == DC_STATUS_SUCCESS && on_gasmix) {
		for (unsigned int i = 0; i < gasmix_count; i++) {
			dc_gasmix_t gasmix;
			if (dc_parser_get_field (parser, DC_FIELD_GASMIX, i, &gasmix) == DC_STATUS_SUCCESS) {
				on_gasmix (userdata, (int32_t) i, gasmix.oxygen, gasmix.helium, (int32_t) gasmix.usage);
			}
		}
	}

	unsigned int tank_count = 0;
	if (dc_parser_get_field (parser, DC_FIELD_TANK_COUNT, 0, &tank_count) == DC_STATUS_SUCCESS && on_tank) {
		for (unsigned int i = 0; i < tank_count; i++) {
			dc_tank_t tank;
			if (dc_parser_get_field (parser, DC_FIELD_TANK, i, &tank) == DC_STATUS_SUCCESS) {
				on_tank (userdata, (int32_t) i, tank.beginpressure, tank.endpressure, (int32_t) tank.usage);
			}
		}
	}

	/* Dive-level fields through the sample callback, see the header. */
	if (on_sample) {
		dc_salinity_t salinity;
		if (dc_parser_get_field (parser, DC_FIELD_SALINITY, 0, &salinity) == DC_STATUS_SUCCESS)
			on_sample (userdata, 0, DIVE_PARSER_FIELD_SALINITY, salinity.density, (int32_t) salinity.type);
		double atmospheric = 0.0;
		if (dc_parser_get_field (parser, DC_FIELD_ATMOSPHERIC, 0, &atmospheric) == DC_STATUS_SUCCESS)
			on_sample (userdata, 0, DIVE_PARSER_FIELD_ATMOSPHERIC, atmospheric, -1);
	}

	sample_context_t sample_ctx;
	sample_ctx.callback = on_sample;
	sample_ctx.userdata = userdata;
	sample_ctx.current_time_ms = 0;
	status = dc_parser_samples_foreach (parser, sample_callback, &sample_ctx);

	dc_parser_destroy (parser);
	dc_context_free (context);

	if (status != DC_STATUS_SUCCESS) {
		if (out_error_message) {
			char buffer[96];
			snprintf (buffer, sizeof (buffer), "dc_parser_samples_foreach failed (status %d).", (int) status);
			*out_error_message = dive_parser_strdup (buffer);
		}
		return status == DC_STATUS_DATAFORMAT ? DIVE_PARSER_ERROR_DATAFORMAT : DIVE_PARSER_ERROR_IO;
	}

	return DIVE_PARSER_OK;
}
