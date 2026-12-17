/*
Headless render test for the Privacy Mosaic Filter (spike).
SPDX-License-Identifier: GPL-2.0-or-later

Test-only harness (not shipped in the plugin). It starts libobs with the
OpenGL renderer on an X11 display (run it under Xvfb), loads the built plugin
module, attaches the filter to a synthetic test-pattern source, renders into a
texrender, and copies the result back to the CPU *in this test only* to
check the pixels. The plugin itself never reads frames back to the CPU.

Checks:
  T1 module loads and the filter id is registered
  T2 pixels outside the rectangle are bit-identical to the unfiltered source
  T3 inside the rectangle every mosaic cell is uniform (+-1) and the area differs from the source
  T4 property change (rect + cell size) takes effect on the very next render
  T5 disabling the filter gives an image identical to the unfiltered source
  T6 empty rectangle (w=0) is a pass-through
  T7 after removing the filter and obs_shutdown(), bnum_allocs() == 0 (no bmem leak)
Log output is bounded: libobs log lines are counted and only the first
LOG_PRINT_LIMIT are printed.
*/

#include <obs.h>
#include <obs-module.h>
#include <obs-nix-platform.h>
#include <graphics/vec4.h>
#include <util/base.h>
#include <util/bmem.h>
#include <util/platform.h>

#include <X11/Xlib.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define W 320
#define H 180
#define FILTER_ID "privacy_mosaic_spike_filter"
#define LOG_PRINT_LIMIT 200

static int log_lines = 0;
static int log_errors = 0;
static int log_leak_lines = 0;
static int plugin_settings_lines = 0;
static int plugin_suppressed_lines = 0;

static void log_handler(int lvl, const char *fmt, va_list args, void *param)
{
	(void)param;
	char buf[4096];
	vsnprintf(buf, sizeof(buf), fmt, args);
	log_lines++;
	if (lvl <= LOG_ERROR)
		log_errors++;
	if (strstr(buf, "leak"))
		log_leak_lines++;
	if (strstr(buf, "[privacy-mosaic-spike]") && strstr(buf, "settings: rect="))
		plugin_settings_lines++;
	if (strstr(buf, "[privacy-mosaic-spike]") && strstr(buf, "suppressed"))
		plugin_suppressed_lines++;
	if (log_lines <= LOG_PRINT_LIMIT)
		fprintf(stderr, "[libobs %d] %s\n", lvl, buf);
	else if (log_lines == LOG_PRINT_LIMIT + 1)
		fprintf(stderr, "[test] further libobs log lines suppressed\n");
}

/* ---- synthetic test-pattern source (test only) ---- */
struct pattern {
	gs_texture_t *tex;
};

static const char *pattern_name(void *u)
{
	(void)u;
	return "test pattern";
}

static uint8_t pattern_px(int x, int y, int c)
{
	switch (c) {
	case 0:
		return (uint8_t)((x * 37 + y * 11) & 0xff);
	case 1:
		return (uint8_t)((x * 5 + y * 29) & 0xff);
	case 2:
		return (uint8_t)(((x ^ y) * 7) & 0xff);
	default:
		return 255;
	}
}

static void *pattern_create(obs_data_t *s, obs_source_t *src)
{
	(void)s;
	(void)src;
	struct pattern *p = bzalloc(sizeof(*p));
	uint8_t *data = bmalloc(W * H * 4);
	for (int y = 0; y < H; y++)
		for (int x = 0; x < W; x++)
			for (int c = 0; c < 4; c++)
				data[(y * W + x) * 4 + c] = pattern_px(x, y, c);
	const uint8_t *planes[1] = {data};
	obs_enter_graphics();
	p->tex = gs_texture_create(W, H, GS_RGBA, 1, planes, 0);
	obs_leave_graphics();
	bfree(data);
	return p;
}

static void pattern_destroy(void *d)
{
	struct pattern *p = d;
	obs_enter_graphics();
	gs_texture_destroy(p->tex);
	obs_leave_graphics();
	bfree(p);
}

static uint32_t pattern_w(void *d)
{
	(void)d;
	return W;
}
static uint32_t pattern_h(void *d)
{
	(void)d;
	return H;
}

static void pattern_render(void *d, gs_effect_t *e)
{
	(void)e;
	struct pattern *p = d;
	gs_effect_t *eff = obs_get_base_effect(OBS_EFFECT_DEFAULT);
	gs_effect_set_texture(gs_effect_get_param_by_name(eff, "image"), p->tex);
	while (gs_effect_loop(eff, "Draw"))
		gs_draw_sprite(p->tex, 0, W, H);
}

static struct obs_source_info pattern_info = {
	.id = "test_pattern_source",
	.type = OBS_SOURCE_TYPE_INPUT,
	.output_flags = OBS_SOURCE_VIDEO | OBS_SOURCE_CUSTOM_DRAW,
	.get_name = pattern_name,
	.create = pattern_create,
	.destroy = pattern_destroy,
	.get_width = pattern_w,
	.get_height = pattern_h,
	.video_render = pattern_render,
};

/* ---- render + readback (test only) ---- */
static int render_to(obs_source_t *src, uint8_t *out)
{
	int ok = 0;
	obs_enter_graphics();
	gs_texrender_t *tr = gs_texrender_create(GS_RGBA, GS_ZS_NONE);
	gs_stagesurf_t *ss = gs_stagesurface_create(W, H, GS_RGBA);
	if (gs_texrender_begin(tr, W, H)) {
		struct vec4 clear;
		vec4_zero(&clear);
		gs_clear(GS_CLEAR_COLOR, &clear, 0.0f, 0);
		gs_ortho(0.0f, (float)W, 0.0f, (float)H, -100.0f, 100.0f);
		gs_blend_state_push();
		gs_blend_function(GS_BLEND_ONE, GS_BLEND_ZERO);
		obs_source_video_render(src);
		gs_blend_state_pop();
		gs_texrender_end(tr);

		gs_stage_texture(ss, gs_texrender_get_texture(tr));
		uint8_t *data;
		uint32_t linesize;
		if (gs_stagesurface_map(ss, &data, &linesize)) {
			for (int y = 0; y < H; y++)
				memcpy(out + y * W * 4, data + y * linesize, W * 4);
			gs_stagesurface_unmap(ss);
			ok = 1;
		}
	}
	gs_stagesurface_destroy(ss);
	gs_texrender_destroy(tr);
	obs_leave_graphics();
	return ok;
}

struct rect {
	int x, y, w, h, cell;
};

static int inside(const struct rect *r, int x, int y)
{
	return x >= r->x && y >= r->y && x < r->x + r->w && y < r->y + r->h;
}

static int failures = 0;
#define CHECK(cond, ...)                                  \
	do {                                              \
		if (cond) {                               \
			printf("PASS ");                  \
		} else {                                  \
			printf("FAIL ");                  \
			failures++;                       \
		}                                         \
		printf(__VA_ARGS__);                      \
		printf("\n");                             \
	} while (0)

/* write an RGB PPM (test evidence image, fixed size, overwritten each run) */
static void dump_ppm(const char *path, const uint8_t *img)
{
	if (!path)
		return;
	FILE *f = fopen(path, "wb");
	if (!f)
		return;
	fprintf(f, "P6\n%d %d\n255\n", W, H);
	for (int i = 0; i < W * H; i++)
		fwrite(img + i * 4, 1, 3, f);
	fclose(f);
}

/* returns number of pixels outside r that differ from ref */
static long diff_outside(const uint8_t *img, const uint8_t *ref, const struct rect *r)
{
	long n = 0;
	for (int y = 0; y < H; y++)
		for (int x = 0; x < W; x++)
			if (!inside(r, x, y) && memcmp(img + (y * W + x) * 4, ref + (y * W + x) * 4, 4) != 0)
				n++;
	return n;
}

/* max channel spread inside any single mosaic cell, and count of pixels in r differing from ref */
static void inspect_inside(const uint8_t *img, const uint8_t *ref, const struct rect *r, int *max_spread,
			   long *changed)
{
	*max_spread = 0;
	*changed = 0;
	for (int cy = r->y; cy < r->y + r->h; cy += r->cell) {
		for (int cx = r->x; cx < r->x + r->w; cx += r->cell) {
			int lo[4] = {255, 255, 255, 255}, hi[4] = {0, 0, 0, 0};
			for (int y = cy; y < cy + r->cell && y < r->y + r->h; y++) {
				for (int x = cx; x < cx + r->cell && x < r->x + r->w; x++) {
					const uint8_t *p = img + (y * W + x) * 4;
					for (int c = 0; c < 4; c++) {
						if (p[c] < lo[c])
							lo[c] = p[c];
						if (p[c] > hi[c])
							hi[c] = p[c];
					}
					if (memcmp(p, ref + (y * W + x) * 4, 4) != 0)
						(*changed)++;
				}
			}
			for (int c = 0; c < 4; c++)
				if (hi[c] - lo[c] > *max_spread)
					*max_spread = hi[c] - lo[c];
		}
	}
}

static void set_rect(obs_source_t *filter, const struct rect *r)
{
	obs_data_t *s = obs_data_create();
	obs_data_set_int(s, "rect_x", r->x);
	obs_data_set_int(s, "rect_y", r->y);
	obs_data_set_int(s, "rect_w", r->w);
	obs_data_set_int(s, "rect_h", r->h);
	obs_data_set_int(s, "cell_size", r->cell);
	obs_source_update(filter, s);
	obs_data_release(s);
	/* libobs defers update() of video sources to the next video tick
	 * (obs_source_video_tick, graphics thread, 30 fps here). Wait ~3 frames. */
	os_sleep_ms(100);
}

static void check_mosaic(const char *tag, obs_source_t *src, const uint8_t *ref, const struct rect *r, uint8_t *img)
{
	CHECK(render_to(src, img), "%s render+readback", tag);
	long out_diff = diff_outside(img, ref, r);
	int spread;
	long changed;
	inspect_inside(img, ref, r, &spread, &changed);
	long area = (long)r->w * r->h;
	CHECK(out_diff == 0, "%s outside-rect pixels identical to source (diff=%ld)", tag, out_diff);
	CHECK(spread <= 1, "%s every %dpx cell uniform (max channel spread=%d)", tag, r->cell, spread);
	CHECK(changed > area / 2, "%s rect area mosaicked (%ld/%ld px changed)", tag, changed, area);
}

int main(int argc, char **argv)
{
	if (argc < 3) {
		fprintf(stderr, "usage: %s <plugin.so> <plugin-data-dir> [image-out-dir]\n", argv[0]);
		return 2;
	}
	base_set_log_handler(log_handler, NULL);

	Display *dpy = XOpenDisplay(NULL);
	if (!dpy) {
		fprintf(stderr, "no X display (run under xvfb-run)\n");
		return 2;
	}
	obs_set_nix_platform(OBS_NIX_PLATFORM_X11_EGL);
	obs_set_nix_platform_display(dpy);

	if (!obs_startup("en-US", NULL, NULL)) {
		fprintf(stderr, "obs_startup failed\n");
		return 1;
	}
	printf("libobs version: %s (API %d.%d.%d)\n", obs_get_version_string(), LIBOBS_API_MAJOR_VER,
	       LIBOBS_API_MINOR_VER, LIBOBS_API_PATCH_VER);

	struct obs_video_info ovi = {
		.graphics_module = "libobs-opengl",
		.fps_num = 30,
		.fps_den = 1,
		.base_width = W,
		.base_height = H,
		.output_width = W,
		.output_height = H,
		.output_format = VIDEO_FORMAT_NV12,
		.adapter = 0,
		.gpu_conversion = true,
		.colorspace = VIDEO_CS_709,
		.range = VIDEO_RANGE_PARTIAL,
		.scale_type = OBS_SCALE_BICUBIC,
	};
	int vr = obs_reset_video(&ovi);
	if (vr != OBS_VIDEO_SUCCESS) {
		fprintf(stderr, "obs_reset_video failed: %d\n", vr);
		obs_shutdown();
		return 1;
	}
	obs_enter_graphics();
	printf("renderer: %s\n", gs_get_device_name());
	obs_leave_graphics();

	obs_register_source(&pattern_info);

	obs_module_t *mod = NULL;
	int mr = obs_open_module(&mod, argv[1], argv[2]);
	bool inited = mr == MODULE_SUCCESS && obs_init_module(mod);
	CHECK(inited, "T1 module open/init (open rc=%d)", mr);
	const char *fname = obs_source_get_display_name(FILTER_ID);
	CHECK(fname != NULL, "T1 filter id '%s' registered, display name '%s'", FILTER_ID, fname ? fname : "(null)");
	if (!inited || !fname) {
		obs_shutdown();
		return 1;
	}

	obs_source_t *src = obs_source_create("test_pattern_source", "pattern", NULL, NULL);
	uint8_t *ref = bmalloc(W * H * 4);
	uint8_t *img = bmalloc(W * H * 4);
	CHECK(render_to(src, ref), "reference render (no filter)");

	struct rect r1 = {40, 30, 120, 90, 16};
	obs_data_t *s = obs_data_create();
	obs_data_set_int(s, "rect_x", r1.x);
	obs_data_set_int(s, "rect_y", r1.y);
	obs_data_set_int(s, "rect_w", r1.w);
	obs_data_set_int(s, "rect_h", r1.h);
	obs_data_set_int(s, "cell_size", r1.cell);
	obs_source_t *filter = obs_source_create(FILTER_ID, "mosaic", s, NULL);
	obs_data_release(s);
	CHECK(filter != NULL, "filter instance created");
	obs_source_filter_add(src, filter);

	check_mosaic("T2/T3 rect1", src, ref, &r1, img);
	if (argc > 3) {
		char path[1024];
		snprintf(path, sizeof(path), "%s/reference.ppm", argv[3]);
		dump_ppm(path, ref);
		snprintf(path, sizeof(path), "%s/mosaic-rect1.ppm", argv[3]);
		dump_ppm(path, img);
	}

	/* T4: property change takes effect on the next render; old area returns to pass-through */
	struct rect r2 = {200, 100, 101, 77, 24}; /* odd sizes -> clipped edge cells */
	set_rect(filter, &r2);
	check_mosaic("T4 rect2", src, ref, &r2, img);
	long old_area_diff = 0;
	for (int y = r1.y; y < r1.y + r1.h; y++)
		for (int x = r1.x; x < r1.x + r1.w; x++)
			if (memcmp(img + (y * W + x) * 4, ref + (y * W + x) * 4, 4) != 0)
				old_area_diff++;
	CHECK(old_area_diff == 0, "T4 previous rect area back to pass-through (diff=%ld)", old_area_diff);

	/* rect partly outside the source is clipped */
	struct rect r3 = {280, 150, 500, 500, 8};
	set_rect(filter, &r3);
	struct rect r3c = {280, 150, W - 280, H - 150, 8};
	check_mosaic("T4 rect3 clipped at edge", src, ref, &r3c, img);

	/* T5: disable = identical to source */
	obs_source_set_enabled(filter, false);
	CHECK(render_to(src, img), "T5 render disabled");
	CHECK(memcmp(img, ref, W * H * 4) == 0, "T5 disabled filter output identical to source");
	obs_source_set_enabled(filter, true);

	/* T6: empty rectangle = pass-through */
	struct rect r4 = {10, 10, 0, 50, 16};
	set_rect(filter, &r4);
	CHECK(render_to(src, img), "T6 render empty rect");
	CHECK(memcmp(img, ref, W * H * 4) == 0, "T6 empty rect output identical to source");

	/* Bounded-log check: many updates must not produce many log lines */
	int before = log_lines;
	for (int i = 0; i < 200; i++) {
		struct rect rr = {i % 50, i % 40, 60, 60, 4 + i % 30};
		obs_data_t *u = obs_data_create();
		obs_data_set_int(u, "rect_x", rr.x);
		obs_data_set_int(u, "rect_y", rr.y);
		obs_data_set_int(u, "cell_size", rr.cell);
		obs_source_update(filter, u);
		obs_data_release(u);
		os_sleep_ms(40); /* > 1 frame at 30 fps so each update is applied */
	}
	int added = log_lines - before;
	/* plugin limit: 8 "settings" lines per filter instance + 1 suppression notice, in total */
	CHECK(added <= 9 && plugin_settings_lines <= 8 && plugin_suppressed_lines == 1,
	      "bounded logging: 200 updates added %d log lines (settings lines total=%d, suppression notices=%d)",
	      added, plugin_settings_lines, plugin_suppressed_lines);

	/* Throughput sample (llvmpipe/software GL, not representative of real GPUs) */
	set_rect(filter, &r1);
	uint64_t t0 = os_gettime_ns();
	const int N = 60;
	for (int i = 0; i < N; i++)
		render_to(src, img);
	uint64_t t1 = os_gettime_ns();
	printf("INFO %d render+readback iterations: %.3f ms/iter (includes test-side readback)\n", N,
	       (double)(t1 - t0) / 1e6 / N);

	obs_source_filter_remove(src, filter);
	obs_source_release(filter);
	obs_source_release(src);
	bfree(ref);
	bfree(img);

	obs_shutdown();
	long leaks = bnum_allocs();
	CHECK(leaks == 0, "T7 bnum_allocs after obs_shutdown = %ld", leaks);
	XCloseDisplay(dpy);

	printf("libobs log lines: %d (errors: %d, lines mentioning leak: %d)\n", log_lines, log_errors,
	       log_leak_lines);
	printf("RESULT: %s (%d failures)\n", failures ? "FAIL" : "PASS", failures);
	return failures ? 1 : 0;
}
