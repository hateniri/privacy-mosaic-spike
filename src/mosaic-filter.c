/*
Privacy Mosaic Filter (spike)
Copyright (C) 2026 The privacy-mosaic-spike authors

This program is free software; you can redistribute it and/or modify
it under the terms of the GNU General Public License as published by
the Free Software Foundation; either version 2 of the License, or
(at your option) any later version.

This program is distributed in the hope that it will be useful,
but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
GNU General Public License for more details.

You should have received a copy of the GNU General Public License along
with this program. If not, see <https://www.gnu.org/licenses/>
*/

/*
 * Video filter that pixelates one rectangle of its target source.
 *
 * - Rendering is done entirely by a gs_effect pixel shader (data/mosaic.effect).
 *   No texture is staged / mapped / read back to the CPU.
 * - Pixels outside the rectangle are passed through unchanged; if the clamped
 *   rectangle is empty the filter is skipped (obs_source_skip_video_filter).
 * - Settings are stored with atomics in update() (UI thread) and read every
 *   frame in video_render() (graphics thread), so property changes take
 *   effect on the next rendered frame.
 * - Logging goes through blog() only (via obs_log) and is bounded: a fixed
 *   number of update lines per filter instance, one line per lifecycle event,
 *   and never anything per frame. The plugin writes no files of its own.
 */

#include <obs-module.h>
#include <util/threading.h>
#include <plugin-support.h>

#include "mosaic-filter.h"

#define S_X "rect_x"
#define S_Y "rect_y"
#define S_W "rect_w"
#define S_H "rect_h"
#define S_CELL "cell_size"

#define T_(s) obs_module_text(s)

#define RECT_MAX 16384
#define CELL_MIN 2
#define CELL_MAX 512

/* Bounded logging: at most this many "settings updated" lines per instance. */
#define MAX_UPDATE_LOGS_PER_INSTANCE 8

struct mosaic_filter {
	obs_source_t *context;

	gs_effect_t *effect;
	gs_eparam_t *param_tex_size;
	gs_eparam_t *param_rect;
	gs_eparam_t *param_cell_size;

	volatile long rect_x;
	volatile long rect_y;
	volatile long rect_w;
	volatile long rect_h;
	volatile long cell_size;

	long update_log_count;
	bool render_error_logged;
};

static long clamp_long(long v, long lo, long hi)
{
	return v < lo ? lo : (v > hi ? hi : v);
}

static const char *mosaic_get_name(void *unused)
{
	UNUSED_PARAMETER(unused);
	return T_("PrivacyMosaic.Name");
}

static void mosaic_update(void *data, obs_data_t *settings)
{
	struct mosaic_filter *f = data;

	long x = clamp_long((long)obs_data_get_int(settings, S_X), 0, RECT_MAX);
	long y = clamp_long((long)obs_data_get_int(settings, S_Y), 0, RECT_MAX);
	long w = clamp_long((long)obs_data_get_int(settings, S_W), 0, RECT_MAX);
	long h = clamp_long((long)obs_data_get_int(settings, S_H), 0, RECT_MAX);
	long cell = clamp_long((long)obs_data_get_int(settings, S_CELL), CELL_MIN, CELL_MAX);

	os_atomic_set_long(&f->rect_x, x);
	os_atomic_set_long(&f->rect_y, y);
	os_atomic_set_long(&f->rect_w, w);
	os_atomic_set_long(&f->rect_h, h);
	os_atomic_set_long(&f->cell_size, cell);

	if (f->update_log_count < MAX_UPDATE_LOGS_PER_INSTANCE) {
		f->update_log_count++;
		obs_log(LOG_INFO, "'%s' settings: rect=(%ld,%ld %ldx%ld) cell=%ld", obs_source_get_name(f->context), x,
			y, w, h, cell);
		if (f->update_log_count == MAX_UPDATE_LOGS_PER_INSTANCE)
			obs_log(LOG_INFO, "'%s' further settings logs suppressed (limit %d)",
				obs_source_get_name(f->context), MAX_UPDATE_LOGS_PER_INSTANCE);
	}
}

static void mosaic_destroy(void *data)
{
	struct mosaic_filter *f = data;

	if (f->effect) {
		obs_enter_graphics();
		gs_effect_destroy(f->effect);
		obs_leave_graphics();
	}

	obs_log(LOG_INFO, "filter destroyed");
	bfree(f);
}

static void *mosaic_create(obs_data_t *settings, obs_source_t *context)
{
	struct mosaic_filter *f = bzalloc(sizeof(struct mosaic_filter));
	char *effect_path = obs_module_file("mosaic.effect");

	f->context = context;

	if (!effect_path) {
		obs_log(LOG_ERROR, "mosaic.effect not found in module data directory");
		bfree(f);
		return NULL;
	}

	obs_enter_graphics();
	char *errors = NULL;
	f->effect = gs_effect_create_from_file(effect_path, &errors);
	if (f->effect) {
		f->param_tex_size = gs_effect_get_param_by_name(f->effect, "tex_size");
		f->param_rect = gs_effect_get_param_by_name(f->effect, "rect");
		f->param_cell_size = gs_effect_get_param_by_name(f->effect, "cell_size");
	}
	obs_leave_graphics();

	if (!f->effect || !f->param_tex_size || !f->param_rect || !f->param_cell_size) {
		obs_log(LOG_ERROR, "failed to load %s: %s", effect_path, errors ? errors : "(no compiler output)");
		bfree(errors);
		bfree(effect_path);
		mosaic_destroy(f);
		return NULL;
	}

	bfree(errors);
	bfree(effect_path);

	obs_log(LOG_INFO, "filter created");
	mosaic_update(f, settings);
	return f;
}

static const enum gs_color_space supported_spaces[] = {
	GS_CS_SRGB,
	GS_CS_SRGB_16F,
	GS_CS_709_EXTENDED,
};

static void mosaic_render(void *data, gs_effect_t *effect)
{
	UNUSED_PARAMETER(effect);
	struct mosaic_filter *f = data;

	obs_source_t *target = obs_filter_get_target(f->context);
	if (!target) {
		obs_source_skip_video_filter(f->context);
		return;
	}

	const uint32_t tw = obs_source_get_width(target);
	const uint32_t th = obs_source_get_height(target);

	if (tw == 0 || th == 0) {
		obs_source_skip_video_filter(f->context);
		return;
	}

	/* Clamp the rectangle to the source; an empty rectangle means pass-through. */
	long x = clamp_long(os_atomic_load_long(&f->rect_x), 0, (long)tw);
	long y = clamp_long(os_atomic_load_long(&f->rect_y), 0, (long)th);
	long w = clamp_long(os_atomic_load_long(&f->rect_w), 0, (long)tw - x);
	long h = clamp_long(os_atomic_load_long(&f->rect_h), 0, (long)th - y);
	long cell = os_atomic_load_long(&f->cell_size);

	if (w == 0 || h == 0) {
		obs_source_skip_video_filter(f->context);
		return;
	}

	const enum gs_color_space space =
		obs_source_get_color_space(target, OBS_COUNTOF(supported_spaces), supported_spaces);
	const enum gs_color_format format = gs_get_format_from_space(space);

	if (!obs_source_process_filter_begin_with_color_space(f->context, format, space, OBS_ALLOW_DIRECT_RENDERING)) {
		if (!f->render_error_logged) {
			f->render_error_logged = true;
			obs_log(LOG_WARNING, "'%s' process_filter_begin failed (logged once)",
				obs_source_get_name(f->context));
		}
		return;
	}

	struct vec2 size;
	struct vec4 rect;
	vec2_set(&size, (float)tw, (float)th);
	vec4_set(&rect, (float)x, (float)y, (float)w, (float)h);

	gs_effect_set_vec2(f->param_tex_size, &size);
	gs_effect_set_vec4(f->param_rect, &rect);
	gs_effect_set_float(f->param_cell_size, (float)cell);

	gs_blend_state_push();
	gs_blend_function(GS_BLEND_ONE, GS_BLEND_INVSRCALPHA);
	obs_source_process_filter_end(f->context, f->effect, 0, 0);
	gs_blend_state_pop();
}

static obs_properties_t *mosaic_properties(void *data)
{
	UNUSED_PARAMETER(data);
	obs_properties_t *props = obs_properties_create();

	obs_properties_add_text(props, "info", T_("PrivacyMosaic.Info"), OBS_TEXT_INFO);
	obs_properties_add_int(props, S_X, T_("PrivacyMosaic.X"), 0, RECT_MAX, 1);
	obs_properties_add_int(props, S_Y, T_("PrivacyMosaic.Y"), 0, RECT_MAX, 1);
	obs_properties_add_int(props, S_W, T_("PrivacyMosaic.Width"), 0, RECT_MAX, 1);
	obs_properties_add_int(props, S_H, T_("PrivacyMosaic.Height"), 0, RECT_MAX, 1);
	obs_properties_add_int_slider(props, S_CELL, T_("PrivacyMosaic.CellSize"), CELL_MIN, CELL_MAX, 1);

	return props;
}

static void mosaic_defaults(obs_data_t *settings)
{
	obs_data_set_default_int(settings, S_X, 0);
	obs_data_set_default_int(settings, S_Y, 0);
	obs_data_set_default_int(settings, S_W, 320);
	obs_data_set_default_int(settings, S_H, 180);
	obs_data_set_default_int(settings, S_CELL, 24);
}

static enum gs_color_space mosaic_get_color_space(void *data, size_t count, const enum gs_color_space *preferred_spaces)
{
	UNUSED_PARAMETER(count);
	UNUSED_PARAMETER(preferred_spaces);
	struct mosaic_filter *f = data;

	return obs_source_get_color_space(obs_filter_get_target(f->context), OBS_COUNTOF(supported_spaces),
					  supported_spaces);
}

struct obs_source_info privacy_mosaic_filter_info = {
	.id = PRIVACY_MOSAIC_FILTER_ID,
	.type = OBS_SOURCE_TYPE_FILTER,
	.output_flags = OBS_SOURCE_VIDEO | OBS_SOURCE_SRGB,
	.get_name = mosaic_get_name,
	.create = mosaic_create,
	.destroy = mosaic_destroy,
	.update = mosaic_update,
	.video_render = mosaic_render,
	.get_properties = mosaic_properties,
	.get_defaults = mosaic_defaults,
	.video_get_color_space = mosaic_get_color_space,
};
