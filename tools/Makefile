CROSS_COMPILE ?= arm-linux-gnueabihf-
CC = $(CROSS_COMPILE)gcc
CFLAGS ?= -O2 -Wall -Wextra -std=gnu99 -static

TARGETS = fbkeyboard/fbkeyboard vita-input-mapper/vita-input-mapper fbdoom/fbdoom vita-tun/vita-tun vita-powerd/vita-powerd vita-webui/vita-webui-server vita-gui/vita-wifi-gui vita-gui/vita-cpu-gui vita-gui/vita-reboot-gui vita-gui/vita-welcome-gui vita-gui/vita-gpu-gui vita-drm-test/vita-drm-test vita-gles/vita-gl-test vita-installer/vita-installer vita-splash/vita-splash

.PHONY: all clean fbdoom/fbdoom

all: $(TARGETS)

fbkeyboard/fbkeyboard: fbkeyboard/fbkeyboard.c
	$(CC) $(CFLAGS) -o $@ $<

vita-input-mapper/vita-input-mapper: vita-input-mapper/vita-input-mapper.c
	$(CC) $(CFLAGS) -o $@ $< -lm

vita-tun/vita-tun: vita-tun/vita-tun.c
	$(CC) $(CFLAGS) -o $@ $<

vita-powerd/vita-powerd: vita-powerd/vita-powerd.c
	$(CC) $(CFLAGS) -o $@ $<

vita-webui/vita-webui-server: vita-webui/vita-webui-server.c
	$(CC) $(CFLAGS) -o $@ $<

vita-gui/vita-wifi-gui: vita-gui/vita-wifi-gui.c vita-gui/x11_mini.c ../app/debugScreenFont.c
	$(CC) $(CFLAGS) -o $@ vita-gui/vita-wifi-gui.c vita-gui/x11_mini.c ../app/debugScreenFont.c

vita-gui/vita-cpu-gui: vita-gui/vita-cpu-gui.c vita-gui/x11_mini.c ../app/debugScreenFont.c
	$(CC) $(CFLAGS) -o $@ vita-gui/vita-cpu-gui.c vita-gui/x11_mini.c ../app/debugScreenFont.c

vita-gui/vita-reboot-gui: vita-gui/vita-reboot-gui.c vita-gui/x11_mini.c ../app/debugScreenFont.c
	$(CC) $(CFLAGS) -o $@ vita-gui/vita-reboot-gui.c vita-gui/x11_mini.c ../app/debugScreenFont.c

vita-gui/vita-welcome-gui: vita-gui/vita-welcome-gui.c vita-gui/x11_mini.c ../app/debugScreenFont.c
	$(CC) $(CFLAGS) -o $@ vita-gui/vita-welcome-gui.c vita-gui/x11_mini.c ../app/debugScreenFont.c

vita-gui/vita-gpu-gui: vita-gui/vita-gpu-gui.c vita-gui/x11_mini.c ../app/debugScreenFont.c
	$(CC) $(CFLAGS) -o $@ vita-gui/vita-gpu-gui.c vita-gui/x11_mini.c ../app/debugScreenFont.c

vita-drm-test/vita-drm-test: vita-drm-test/vita-drm-test.c
	$(CC) $(CFLAGS) -o $@ $< -lm

vita-gles/vita-gl-test: vita-gles/vita-gl-test.c vita-gles/vita_egl.c vita-gles/vita_gles2.c vita-gles/vita_glsl_usse.c vita-gles/vita_glsl_usse.h vita-gles/vita_gbm.c vita-gles/vita_gl_internal.h
	$(CC) -march=armv7-a -mfpu=neon -mno-unaligned-access -O2 -Wall -Wextra -std=gnu99 -Wno-unused-parameter -D_FILE_OFFSET_BITS=64 -DVITA_GL_NO_X11_DLOPEN -o $@ vita-gles/vita-gl-test.c vita-gles/vita_egl.c vita-gles/vita_gles2.c vita-gles/vita_glsl_usse.c vita-gles/vita_gbm.c -lm

vita-installer/vita-installer: vita-installer/vita-installer.c ../app/md3_fonts.c ../app/md3_fonts.h ../design/md3_tokens.h
	$(CC) $(CFLAGS) -o $@ vita-installer/vita-installer.c ../app/md3_fonts.c -lm

vita-splash/vita-splash: vita-splash/vita-splash.c ../app/md3_fonts.c ../app/md3_fonts.h ../design/md3_tokens.h
	$(CC) $(CFLAGS) -o $@ vita-splash/vita-splash.c ../app/md3_fonts.c -lm

fbdoom/fbdoom:
	$(MAKE) -C fbdoom CROSS_COMPILE=$(CROSS_COMPILE) NOSDL=1

clean:
	rm -f fbkeyboard/fbkeyboard vita-input-mapper/vita-input-mapper vita-tun/vita-tun vita-powerd/vita-powerd vita-webui/vita-webui-server vita-gui/vita-gui vita-gui/vita-wifi-gui vita-gui/vita-cpu-gui vita-gui/vita-reboot-gui vita-gui/vita-welcome-gui vita-gui/vita-gpu-gui vita-drm-test/vita-drm-test vita-gles/vita-gl-test vita-installer/vita-installer vita-splash/vita-splash
	$(MAKE) -C fbdoom clean || true
