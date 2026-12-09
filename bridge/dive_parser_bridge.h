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

#ifndef DIVE_NATIVE_DIVE_PARSER_BRIDGE_H
#define DIVE_NATIVE_DIVE_PARSER_BRIDGE_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

enum {
	DIVE_PARSER_OK = 0,
	DIVE_PARSER_ERROR_UNSUPPORTED_MODEL = 1,
	DIVE_PARSER_ERROR_OPEN_FAILED = 2,
	DIVE_PARSER_ERROR_DATAFORMAT = 3,
	DIVE_PARSER_ERROR_IO = 4,
};

/* One configured gas mix (composition only; see dive_parser_tank_cb for
 * pressure and the oxygen/diluent/bailout usage tag). `usage` mirrors
 * dc_usage_t (0=none, 1=oxygen, 2=diluent, 3=sidemount) but for
 * Shearwater CCR dives is only ever DILUENT or NONE here - the
 * oxygen/diluent distinction for CCR gases comes from the matching tank
 * entry (same index), not from the gas mix itself. */
typedef void (*dive_parser_gasmix_cb) (
	void *userdata,
	int32_t index,
	double oxygen_fraction,
	double helium_fraction,
	int32_t usage);

/* One tank/cylinder slot, matched to the gas mix at the same `index`.
 * Pressures are 0 when the dive computer has no transmitter data for
 * that slot (e.g. no AI transmitter paired) - the caller decides
 * whether 0 means "unavailable". */
typedef void (*dive_parser_tank_cb) (
	void *userdata,
	int32_t index,
	double begin_pressure_bar,
	double end_pressure_bar,
	int32_t usage);

/*
 * One profile sample field. libdivecomputer's convention is a DC_SAMPLE_TIME
 * callback marking the elapsed time for a batch of readings, immediately
 * followed by zero or more other sample callbacks (depth, temperature,
 * ppo2, setpoint, cns, ...) that all belong to that same instant; this
 * bridge tracks that running time itself and includes it on every
 * callback, so the Dart side does not have to replicate the bookkeeping.
 *
 * `type` is a dc_sample_type_t value. `value_a` carries the primary
 * numeric reading (meters for depth, Celsius for temperature, bar for
 * setpoint/ppo2, a 0-1 fraction for cns). `value_b` carries a secondary
 * integer when relevant (the O2 cell index 0-2 for DC_SAMPLE_PPO2, the
 * gas mix index for DC_SAMPLE_GASMIX), or -1 when not applicable.
 */
/*
 * Synthetic `type` values (not part of dc_sample_type_t, chosen well
 * above its range) used to pass data the sample stream alone cannot carry
 * without changing this function's FFI signature:
 *
 * - DC_SAMPLE_DECO (12) itself carries the stop depth in `value_a`
 *   (meters, 0 for NDL) and the dc_deco_type_t in `value_b`
 *   (0=NDL, 1=safety stop, 2=deco stop, 3=deep stop); it is immediately
 *   followed by DIVE_PARSER_SAMPLE_DECO_TIME (`value_b` = NDL minutes left
 *   or stop duration, in seconds) and DIVE_PARSER_SAMPLE_DECO_TTS
 *   (`value_b` = time to surface in seconds).
 * - DIVE_PARSER_FIELD_SALINITY and DIVE_PARSER_FIELD_ATMOSPHERIC are
 *   dive-level fields, emitted once with time_ms = 0 before the first
 *   sample: salinity has the water density (kg/m3) in `value_a` and
 *   dc_water_t (0=fresh, 1=salt) in `value_b`; atmospheric has the
 *   surface pressure in bar in `value_a`.
 */
#define DIVE_PARSER_SAMPLE_DECO_TIME 100
#define DIVE_PARSER_SAMPLE_DECO_TTS 101
#define DIVE_PARSER_FIELD_SALINITY 200
#define DIVE_PARSER_FIELD_ATMOSPHERIC 201

typedef void (*dive_parser_sample_cb) (
	void *userdata,
	uint32_t time_ms,
	int32_t type,
	double value_a,
	int32_t value_b);

/*
 * Parses a raw dive dump (as downloaded via dive_bridge_download, one
 * dive's bytes) using libdivecomputer's parser API for the given
 * DC_FAMILY_SHEARWATER_PETREL model id (see dive_descriptor.h). This is a
 * fast, synchronous, CPU-only operation (no I/O) and can be called
 * directly from any thread/isolate without the isolate dance
 * dive_bridge_download() needs.
 *
 * Fields libdivecomputer does not expose directly for this family
 * (average depth, surface/min temperature) are intentionally NOT
 * computed here: the caller derives them from the sample stream, since
 * that keeps this bridge a thin, testable-by-inspection data source
 * rather than a second place with normalization logic.
 *
 * `out_gf_low`/`out_gf_high` are -1 when the dive computer was not using
 * a Buhlmann/GF-based algorithm (or the field is unavailable).
 *
 * `out_divemode_type` mirrors dc_divemode_t (parser.h): 0=freedive,
 * 1=gauge, 2=OC (open circuit), 3=CCR (closed circuit rebreather),
 * 4=SCR (semi-closed circuit rebreather); -1 when unavailable.
 *
 * On failure, `*out_error_message` receives a newly allocated technical
 * description; the caller owns it and must free it with
 * dive_bridge_free_string() (declared in dive_bridge.h).
 */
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
	char **out_error_message);

/* Same as dive_parser_parse() for any libdivecomputer family (dc_family_t;
 * 0 = DC_FAMILY_SHEARWATER_PETREL). */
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
	char **out_error_message);

#ifdef __cplusplus
}
#endif

#endif /* DIVE_NATIVE_DIVE_PARSER_BRIDGE_H */
