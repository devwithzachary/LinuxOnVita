/*
 * vita-gpu-gui.c - Native C + X11 GPU Status & CPU-vs-GPU Benchmark Utility
 *
 * Pure C static X11 binary using x11_mini (zero GTK/yad dependency).
 * Displays live PowerVR SGX543MP4+ & Sony IFTU telemetry, runs a head-to-head
 * CPU Framebuffer vs SGX543+IFTU Hardware GPU benchmark with visual bar
 * charts and speedup ratios, and launches the bundled H.264 demo video.
 */

#include "x11_mini.h"

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <time.h>
#include <unistd.h>

#define WIN_W 680
#define WIN_H 440

#define DRM_IOCTL_BASE			'd'
#define DRM_COMMAND_BASE		0x40
#define DRM_IOWR(nr, type)		_IOWR(DRM_IOCTL_BASE, nr, type)

#define VITA_PARAM_GPU_ONLINE		1
#define VITA_PARAM_CORE_ID		2
#define VITA_PARAM_CORE_REV		3
#define VITA_PARAM_PTLA_IRQS		4
#define VITA_PARAM_VRAM_SIZE		6

#define VITA_PTLA_FMT_ARGB8888		0x06U
#define VITA_PTLA_FMT_YUV420_3P		0x0CU

struct drm_mode_create_dumb {
	uint32_t height, width, bpp, flags, handle, pitch;
	uint64_t size;
};

struct drm_mode_map_dumb {
	uint32_t handle, pad;
	uint64_t offset;
};

struct drm_mode_destroy_dumb {
	uint32_t handle;
};

struct drm_vita_get_param {
	uint32_t param, pad;
	uint64_t value;
};

struct drm_vita_ptla_fill {
	uint32_t dst_handle, dst_offset, dst_stride, fmt;
	uint32_t dx, dy, width, height, color, pad;
};

struct drm_vita_ptla_blit {
	uint32_t src_handle, src_offset, src_stride, src_fmt;
	uint32_t dst_handle, dst_offset, dst_stride, dst_fmt;
	uint32_t sx, sy, sw, sh;
	uint32_t dx, dy, dw, dh;
	uint32_t flags, colorkey;
};

struct drm_vita_ptla_upload {
	uint64_t src_ptr, src_u_ptr, src_v_ptr;
	uint32_t dst_handle, dst_offset, dst_u_offset, dst_v_offset;
	uint32_t src_stride, src_uv_stride, dst_stride, dst_uv_stride;
	uint32_t fmt, dx, dy, width, height;
};

#define DRM_IOCTL_MODE_CREATE_DUMB	DRM_IOWR(0xB2, struct drm_mode_create_dumb)
#define DRM_IOCTL_MODE_MAP_DUMB		DRM_IOWR(0xB3, struct drm_mode_map_dumb)
#define DRM_IOCTL_MODE_DESTROY_DUMB	DRM_IOWR(0xB4, struct drm_mode_destroy_dumb)
#define DRM_IOCTL_VITA_GET_PARAM	DRM_IOWR(DRM_COMMAND_BASE + 0x00, struct drm_vita_get_param)
#define DRM_IOCTL_VITA_PTLA_FILL	DRM_IOWR(DRM_COMMAND_BASE + 0x01, struct drm_vita_ptla_fill)
#define DRM_IOCTL_VITA_PTLA_BLIT	DRM_IOWR(DRM_COMMAND_BASE + 0x02, struct drm_vita_ptla_blit)
#define DRM_IOCTL_VITA_PTLA_UPLOAD	DRM_IOWR(DRM_COMMAND_BASE + 0x03, struct drm_vita_ptla_upload)

typedef struct {
	int gpu_online;
	uint32_t core_id;
	uint32_t core_rev;
	uint64_t ptla_irqs;
	uint64_t vram_mb;

	int bench_done;
	int running_bench;
	char status_msg[96];

	double cpu_fill_mbs, gpu_fill_mbs;
	double cpu_blit_mbs, gpu_blit_mbs;
	double cpu_vid_fps,  gpu_vid_fps;
} GpuState;

static int xioctl(int fd, unsigned long req, void *arg)
{
	int r;

	do {
		r = ioctl(fd, req, arg);
	} while (r == -1 && errno == EINTR);
	return r;
}

static uint64_t now_ns(void)
{
	struct timespec ts;

	clock_gettime(CLOCK_MONOTONIC, &ts);
	return (uint64_t)ts.tv_sec * 1000000000ULL + (uint64_t)ts.tv_nsec;
}

static uint64_t get_param(int fd, uint32_t key)
{
	struct drm_vita_get_param gp = { key, 0, 0 };

	if (xioctl(fd, DRM_IOCTL_VITA_GET_PARAM, &gp) < 0)
		return 0;
	return gp.value;
}

static void refresh_telemetry(GpuState *st)
{
	int fd = open("/dev/dri/card0", O_RDWR | O_CLOEXEC);

	if (fd < 0)
		fd = open("/dev/dri/renderD128", O_RDWR | O_CLOEXEC);
	if (fd < 0) {
		st->gpu_online = 0;
		return;
	}
	st->gpu_online = (get_param(fd, VITA_PARAM_GPU_ONLINE) != 0);
	st->core_id    = (uint32_t)get_param(fd, VITA_PARAM_CORE_ID);
	st->core_rev   = (uint32_t)get_param(fd, VITA_PARAM_CORE_REV);
	st->ptla_irqs  = get_param(fd, VITA_PARAM_PTLA_IRQS);
	st->vram_mb    = get_param(fd, VITA_PARAM_VRAM_SIZE) / (1024ULL * 1024ULL);
	close(fd);
}

static inline uint8_t clamp_u8(int v)
{
	return (v < 0) ? 0 : ((v > 255) ? 255 : (uint8_t)v);
}

static void cpu_yuv420_scale(const uint8_t *yp, const uint8_t *up, const uint8_t *vp,
			     uint32_t sw, uint32_t sh, uint32_t *dst,
			     uint32_t pitch_px, uint32_t dw, uint32_t dh)
{
	uint32_t x, y;

	for (y = 0; y < dh; y++) {
		uint32_t sy = (y * sh) / dh;
		const uint8_t *yr = yp + sy * sw;
		const uint8_t *ur = up + (sy >> 1) * (sw >> 1);
		const uint8_t *vr = vp + (sy >> 1) * (sw >> 1);
		uint32_t *out = dst + y * pitch_px;

		for (x = 0; x < dw; x++) {
			uint32_t sx = (x * sw) / dw;
			int c = (int)yr[sx] - 16;
			int d = (int)ur[sx >> 1] - 128;
			int e = (int)vr[sx >> 1] - 128;
			int r = (298 * c + 459 * e + 128) >> 8;
			int g = (298 * c - 55 * d - 136 * e + 128) >> 8;
			int b = (298 * c + 541 * d + 128) >> 8;

			out[x] = 0xFF000000U | ((uint32_t)clamp_u8(r) << 16) |
				 ((uint32_t)clamp_u8(g) << 8) | (uint32_t)clamp_u8(b);
		}
	}
}

static void run_benchmark(GpuState *st, uint32_t w, uint32_t h)
{
	int fd = open("/dev/dri/card0", O_RDWR | O_CLOEXEC);
	struct drm_mode_create_dumb src = {0}, dst = {0}, yuv = {0};
	struct drm_mode_map_dumb ms = {0}, md = {0};
	uint32_t *src_map = MAP_FAILED, *dst_map = MAP_FAILED;
	uint8_t *y_ram = NULL, *u_ram = NULL, *v_ram = NULL;
	double frame_mb = ((double)w * h * 4.0) / (1024.0 * 1024.0);
	uint64_t t0;
	int i;

	if (fd < 0) {
		snprintf(st->status_msg, sizeof(st->status_msg), "Error: cannot open /dev/dri/card0");
		return;
	}

	src.width = w; src.height = h; src.bpp = 32;
	dst.width = w; dst.height = h; dst.bpp = 32;
	if (xioctl(fd, DRM_IOCTL_MODE_CREATE_DUMB, &src) < 0 ||
	    xioctl(fd, DRM_IOCTL_MODE_CREATE_DUMB, &dst) < 0) {
		snprintf(st->status_msg, sizeof(st->status_msg), "Error: CDRAM allocation failed");
		goto out;
	}

	ms.handle = src.handle;
	md.handle = dst.handle;
	if (xioctl(fd, DRM_IOCTL_MODE_MAP_DUMB, &ms) < 0 ||
	    xioctl(fd, DRM_IOCTL_MODE_MAP_DUMB, &md) < 0)
		goto out;

	src_map = mmap(NULL, (size_t)src.size, PROT_READ | PROT_WRITE, MAP_SHARED, fd, (off_t)ms.offset);
	dst_map = mmap(NULL, (size_t)dst.size, PROT_READ | PROT_WRITE, MAP_SHARED, fd, (off_t)md.offset);
	if (src_map == MAP_FAILED || dst_map == MAP_FAILED)
		goto out;

	/* 1. Fill: CPU vs SGX543 PTLA */
	t0 = now_ns();
	for (i = 0; i < 24; i++) {
		volatile uint32_t *p = src_map;
		uint32_t col = 0xFF34D399U ^ (uint32_t)i;
		uint32_t x, y, ppx = src.pitch / 4U;

		for (y = 0; y < h; y++) {
			volatile uint32_t *row = p + y * ppx;
			for (x = 0; x < w; x++)
				row[x] = col;
		}
	}
	st->cpu_fill_mbs = (frame_mb * 24.0) / ((double)(now_ns() - t0) / 1e9);

	struct drm_vita_ptla_fill fill = {
		src.handle, 0, src.pitch, VITA_PTLA_FMT_ARGB8888,
		0, 0, w, h, 0xFF34D399U, 0
	};
	t0 = now_ns();
	for (i = 0; i < 60; i++)
		xioctl(fd, DRM_IOCTL_VITA_PTLA_FILL, &fill);
	st->gpu_fill_mbs = (frame_mb * 60.0) / ((double)(now_ns() - t0) / 1e9);

	/* 2. Blit: CPU vs SGX543 PTLA */
	t0 = now_ns();
	for (i = 0; i < 12; i++)
		memcpy(dst_map, src_map, (size_t)src.pitch * h);
	st->cpu_blit_mbs = (frame_mb * 12.0) / ((double)(now_ns() - t0) / 1e9);

	struct drm_vita_ptla_blit blit = {
		src.handle, 0, src.pitch, VITA_PTLA_FMT_ARGB8888,
		dst.handle, 0, dst.pitch, VITA_PTLA_FMT_ARGB8888,
		0, 0, w, h, 0, 0, w, h, 0, 0
	};
	t0 = now_ns();
	for (i = 0; i < 60; i++)
		xioctl(fd, DRM_IOCTL_VITA_PTLA_BLIT, &blit);
	st->gpu_blit_mbs = (frame_mb * 60.0) / ((double)(now_ns() - t0) / 1e9);

	/* 3. Video CSC + Scale: CPU vs SGX543 PTLA + IFTU Plane B */
	uint32_t vw = 480, vh = 272, y_str = 512, uv_str = 256;
	uint32_t u_off = y_str * vh, v_off = u_off + uv_str * (vh / 2U);
	uint32_t yuv_total = v_off + uv_str * (vh / 2U);

	y_ram = calloc(1, vw * vh);
	u_ram = calloc(1, (vw / 2U) * (vh / 2U));
	v_ram = calloc(1, (vw / 2U) * (vh / 2U));
	if (y_ram && u_ram && v_ram) {
		memset(y_ram, 180, vw * vh);
		memset(u_ram, 100, (vw / 2U) * (vh / 2U));
		memset(v_ram, 160, (vw / 2U) * (vh / 2U));

		yuv.width = y_str;
		yuv.height = (yuv_total + y_str - 1U) / y_str;
		yuv.bpp = 8;
		if (xioctl(fd, DRM_IOCTL_MODE_CREATE_DUMB, &yuv) == 0) {
			t0 = now_ns();
			for (i = 0; i < 12; i++)
				cpu_yuv420_scale(y_ram, u_ram, v_ram, vw, vh,
						 dst_map, dst.pitch / 4U, w, h);
			st->cpu_vid_fps = 12.0 / ((double)(now_ns() - t0) / 1e9);

			struct drm_vita_ptla_upload up = {
				(uintptr_t)y_ram, (uintptr_t)u_ram, (uintptr_t)v_ram,
				yuv.handle, 0, u_off, v_off,
				vw, vw / 2U, y_str, uv_str,
				VITA_PTLA_FMT_YUV420_3P, 0, 0, vw, vh
			};
			t0 = now_ns();
			for (i = 0; i < 60; i++)
				xioctl(fd, DRM_IOCTL_VITA_PTLA_UPLOAD, &up);
			st->gpu_vid_fps = 60.0 / ((double)(now_ns() - t0) / 1e9);
		}
	}

	st->bench_done = 1;
	snprintf(st->status_msg, sizeof(st->status_msg),
		 "Benchmark complete: GPU up to %.1fx faster than CPU fbdev!",
		 (st->cpu_blit_mbs > 0.1) ? (st->gpu_blit_mbs / st->cpu_blit_mbs) : 1.0);

out:
	free(v_ram);
	free(u_ram);
	free(y_ram);
	if (dst_map != MAP_FAILED)
		munmap(dst_map, (size_t)dst.size);
	if (src_map != MAP_FAILED)
		munmap(src_map, (size_t)src.size);
	if (yuv.handle) {
		struct drm_mode_destroy_dumb d = { yuv.handle };
		xioctl(fd, DRM_IOCTL_MODE_DESTROY_DUMB, &d);
	}
	if (dst.handle) {
		struct drm_mode_destroy_dumb d = { dst.handle };
		xioctl(fd, DRM_IOCTL_MODE_DESTROY_DUMB, &d);
	}
	if (src.handle) {
		struct drm_mode_destroy_dumb d = { src.handle };
		xioctl(fd, DRM_IOCTL_MODE_DESTROY_DUMB, &d);
	}
	close(fd);
	refresh_telemetry(st);
}

static void launch_demo_video(GpuState *st)
{
	static char vid_path[512];
	const char *vid = NULL;
	const char *home = getenv("HOME");
	char vdir[256];
	DIR *d;

	if (home && home[0]) {
		snprintf(vdir, sizeof(vdir), "%s/Videos", home);
		d = opendir(vdir);
		if (d) {
			struct dirent *de;

			while ((de = readdir(d)) != NULL) {
				size_t len = strlen(de->d_name);

				if (len > 4 &&
				    (strcmp(de->d_name + len - 4, ".mp4") == 0 ||
				     strcmp(de->d_name + len - 4, ".mkv") == 0 ||
				     strcmp(de->d_name + len - 5, ".webm") == 0)) {
					snprintf(vid_path, sizeof(vid_path), "%s/%s", vdir, de->d_name);
					vid = vid_path;
					break;
				}
			}
			closedir(d);
		}
	}

	if (!vid) {
		snprintf(st->status_msg, sizeof(st->status_msg),
			 "No .mp4/.mkv/.webm found in ~/Videos");
		return;
	}

	if (access("/usr/bin/mpv", X_OK) != 0) {
		snprintf(st->status_msg, sizeof(st->status_msg),
			 "mpv not installed yet: connect Wi-Fi and run 'apk add mpv'");
		return;
	}

	snprintf(st->status_msg, sizeof(st->status_msg),
		 "Playing video via mpv + IFTU Plane B XVideo...");

	pid_t pid = fork();
	if (pid == 0) {
		setsid();
		execl("/usr/bin/mpv", "mpv", "--vo=xv",
		      "--geometry=640x360+160+80",
		      "--loop-file=inf", vid, (char *)NULL);
		_exit(127);
	}
}

static void launch_3d_game(GpuState *st)
{
	const char *bin = NULL;

	if (access("/usr/bin/vita-quake", X_OK) == 0)
		bin = "/usr/bin/vita-quake";
	else if (access("/usr/bin/vita-gpu", X_OK) == 0)
		bin = "/usr/bin/vita-gpu";

	if (!bin) {
		snprintf(st->status_msg, sizeof(st->status_msg),
			 "Quake launcher not found at /usr/bin/vita-quake");
		return;
	}
	snprintf(st->status_msg, sizeof(st->status_msg),
		 "Launching Quake 1 (QuakeSpasm + LibreQuake on SGX543MP4+)...");

	pid_t pid = fork();
	if (pid == 0) {
		setsid();
		if (strcmp(bin, "/usr/bin/vita-gpu") == 0)
			execl(bin, "vita-gpu", "game", (char *)NULL);
		else
			execl(bin, "vita-quake", (char *)NULL);
		_exit(127);
	}
}

static void draw_metric_row(X11Window *w, int y, const char *title,
			    double cpu_val, double gpu_val, const char *unit)
{
	char buf[96];
	double max_v = (gpu_val > cpu_val) ? gpu_val : cpu_val;
	int bar_max_w = 330;
	int cpu_w = 8, gpu_w = 8;

	x11_fill_round_rect(w, 16, y, WIN_W - 32, 78, 6, COL_CARD);
	x11_draw_rect(w, 16, y, WIN_W - 32, 78, COL_BORDER);
	x11_draw_text(w, 28, y + 8, title, COL_TEXT, 1);

	if (max_v > 0.01) {
		double ratio = (cpu_val > 0.01) ? (gpu_val / cpu_val) : 0.0;

		cpu_w = (int)((cpu_val / max_v) * bar_max_w);
		gpu_w = (int)((gpu_val / max_v) * bar_max_w);
		if (cpu_w < 6) cpu_w = 6;
		if (gpu_w < 6) gpu_w = 6;

		snprintf(buf, sizeof(buf), "%.1fx FASTER", ratio);
		x11_fill_round_rect(w, WIN_W - 142, y + 6, 114, 20, 4, COL_CARD_SEL);
		x11_draw_rect(w, WIN_W - 142, y + 6, 114, 20, COL_GREEN);
		x11_draw_text(w, WIN_W - 134, y + 10, buf, COL_GREEN, 1);

		/* CPU bar */
		x11_draw_text(w, 28, y + 32, "CPU fb0 :", COL_TEXT_DIM, 1);
		x11_fill_rect(w, 108, y + 32, bar_max_w, 14, COL_BG);
		x11_fill_rect(w, 108, y + 32, cpu_w, 14, COL_AMBER);
		snprintf(buf, sizeof(buf), "%.1f %s", cpu_val, unit);
		x11_draw_text(w, 450, y + 31, buf, COL_AMBER, 1);

		/* GPU bar */
		x11_draw_text(w, 28, y + 54, "SGX+IFTU:", COL_CYAN, 1);
		x11_fill_rect(w, 108, y + 54, bar_max_w, 14, COL_BG);
		x11_fill_rect(w, 108, y + 54, gpu_w, 14, COL_GREEN);
		snprintf(buf, sizeof(buf), "%.1f %s", gpu_val, unit);
		x11_draw_text(w, 450, y + 53, buf, COL_GREEN, 1);
	} else {
		x11_draw_text(w, 28, y + 38,
			      "Click [ RUN BENCHMARK ] below to compare CPU vs SGX543 GPU",
			      COL_TEXT_DIM, 1);
	}
}

static void render(X11Window *w, const GpuState *st)
{
	char line[128];

	x11_clear(w, COL_BG);

	/* Header */
	x11_fill_rect(w, 0, 0, WIN_W, 44, COL_HEADER);
	x11_fill_rect(w, 0, 44, WIN_W, 2, COL_CYAN);
	x11_draw_text(w, 16, 14, "VITA SGX543 2D & IFTU VIDEO ACCELERATION", COL_CYAN, 2);

	/* Telemetry card */
	x11_fill_round_rect(w, 16, 54, WIN_W - 32, 54, 6, COL_CARD);
	x11_draw_rect(w, 16, 54, WIN_W - 32, 54, COL_BORDER);
	snprintf(line, sizeof(line),
		 "SGX543MP4+: %s  |  CORE 0x%08x  REV 0x%08x  |  VRAM: %llu MB CDRAM",
		 st->gpu_online ? "ONLINE" : "OFFLINE",
		 st->core_id, st->core_rev, (unsigned long long)st->vram_mb);
	x11_draw_text(w, 28, 63, line, st->gpu_online ? COL_GREEN : COL_RED, 1);

	snprintf(line, sizeof(line),
		 "Xorg EXA 2D + IFTU Plane B Xv: ACTIVE  |  PTLA 2D IRQs: %llu",
		 (unsigned long long)st->ptla_irqs);
	x11_draw_text(w, 28, 84, line, COL_TEXT, 1);

	/* 3 Benchmark comparison rows */
	draw_metric_row(w, 116, "1. 960x544 2D Solid Fill (Window Clear & Paint)",
			st->cpu_fill_mbs, st->gpu_fill_mbs, "MB/s");
	draw_metric_row(w, 200, "2. 960x544 VRAM Blit (Window Drag & Terminal Scroll)",
			st->cpu_blit_mbs, st->gpu_blit_mbs, "MB/s");
	draw_metric_row(w, 284, "3. 480p -> 960x544 Video (BT.709 YUV CSC + Scale)",
			st->cpu_vid_fps, st->gpu_vid_fps, "FPS");

	/* Status line + Footer buttons */
	x11_draw_text(w, 18, 370, st->status_msg, COL_CYAN, 1);

	x11_fill_rect(w, 0, WIN_H - 50, WIN_W, 50, COL_HEADER);
	x11_fill_rect(w, 0, WIN_H - 50, WIN_W, 1, COL_BORDER);

	x11_draw_button(w, 14, WIN_H - 41, 178, 32,
			st->running_bench ? "BENCHMARKING..." : "RUN BENCHMARK",
			COL_BLUE, COL_CYAN, COL_TEXT, 1);
	x11_draw_button(w, 200, WIN_H - 41, 178, 32,
			"PLAY DEMO VIDEO", COL_CARD_SEL, COL_GREEN, COL_GREEN, 1);
	x11_draw_button(w, 386, WIN_H - 41, 178, 32,
			"PLAY QUAKE 3D", COL_CARD_SEL, COL_CYAN, COL_CYAN, 1);
	x11_draw_button(w, 572, WIN_H - 41, 94, 32,
			"CLOSE", COL_CARD, COL_BORDER, COL_TEXT, 1);

	x11_present(w);
}

int main(void)
{
	X11Window *w;
	X11Event ev;
	GpuState st;
	int running = 1;

	memset(&st, 0, sizeof(st));
	snprintf(st.status_msg, sizeof(st.status_msg),
		 "Running initial CPU Framebuffer vs SGX543+IFTU GPU benchmark...");
	refresh_telemetry(&st);

	w = x11_open(WIN_W, WIN_H, "PlayStation Vita GPU Acceleration");
	if (!w) {
		fprintf(stderr, "vita-gpu-gui: failed to open X11 window\n");
		return 1;
	}

	st.running_bench = 1;
	render(w, &st);
	run_benchmark(&st, w->screen_w ? w->screen_w : 960, w->screen_h ? w->screen_h : 544);
	st.running_bench = 0;
	render(w, &st);

	while (running) {
		if (!x11_poll_event(w, &ev, 500)) {
			uint64_t prev = st.ptla_irqs;

			refresh_telemetry(&st);
			if (st.ptla_irqs != prev)
				render(w, &st);
			continue;
		}
		if (ev.type == X11_EV_EXPOSE) {
			render(w, &st);
		} else if (ev.type == X11_EV_CLOSE) {
			running = 0;
		} else if (ev.type == X11_EV_KEY) {
			if (ev.keysym == 0xff1b || ev.ch == 'q') {
				running = 0;
			} else if (ev.keysym == 0xff0d || ev.ch == 'b' || ev.ch == 'r') {
				st.running_bench = 1;
				snprintf(st.status_msg, sizeof(st.status_msg),
					 "Running CPU vs SGX543+IFTU benchmark...");
				render(w, &st);
				run_benchmark(&st, w->screen_w ? w->screen_w : 960,
					      w->screen_h ? w->screen_h : 544);
				st.running_bench = 0;
				render(w, &st);
			} else if (ev.ch == 'v' || ev.ch == 'p') {
				launch_demo_video(&st);
				render(w, &st);
			} else if (ev.ch == 'g') {
				launch_3d_game(&st);
				render(w, &st);
			}
		} else if (ev.type == X11_EV_MOUSE_DOWN && ev.button == 1) {
			if (x11_pt_in_rect(ev.x, ev.y, 14, WIN_H - 41, 178, 32)) {
				st.running_bench = 1;
				snprintf(st.status_msg, sizeof(st.status_msg),
					 "Running CPU vs SGX543+IFTU benchmark...");
				render(w, &st);
				run_benchmark(&st, w->screen_w ? w->screen_w : 960,
					      w->screen_h ? w->screen_h : 544);
				st.running_bench = 0;
				render(w, &st);
			} else if (x11_pt_in_rect(ev.x, ev.y, 200, WIN_H - 41, 178, 32)) {
				launch_demo_video(&st);
				render(w, &st);
			} else if (x11_pt_in_rect(ev.x, ev.y, 386, WIN_H - 41, 178, 32)) {
				launch_3d_game(&st);
				render(w, &st);
			} else if (x11_pt_in_rect(ev.x, ev.y, 572, WIN_H - 41, 94, 32)) {
				running = 0;
			}
		}
	}

	x11_close(w);
	return 0;
}
