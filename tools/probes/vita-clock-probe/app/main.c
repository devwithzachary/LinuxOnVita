/*
 * main.c - LinuxOnVita Read-Only Clock & Silicon Probe (CLKPRB000 v1.00)
 */

#include <psp2/ctrl.h>
#include <psp2/io/fcntl.h>
#include <psp2/io/stat.h>
#include <psp2/kernel/processmgr.h>
#include <taihen.h>

#include <stdio.h>
#include <string.h>

#include "../../../../app/debugScreen.h"

#define printf psvDebugScreenPrintf

#define TMP_SKPRX "ux0:data/clock_probe.skprx"
#define INFO_TXT  "ux0:data/clock_probe/clock_info.txt"

static int copy_file(const char *src, const char *dst) {
	SceUID in = sceIoOpen(src, SCE_O_RDONLY, 0);
	if (in < 0) return in;

	sceIoMkdir("ux0:data", 0777);
	SceUID out = sceIoOpen(dst, SCE_O_WRONLY | SCE_O_CREAT | SCE_O_TRUNC, 0777);
	if (out < 0) {
		sceIoClose(in);
		return out;
	}

	char buf[4096];
	int n;
	while ((n = sceIoRead(in, buf, sizeof(buf))) > 0) {
		sceIoWrite(out, buf, n);
	}

	sceIoClose(out);
	sceIoClose(in);
	return 0;
}

static void print_info_file(void) {
	SceUID fd = sceIoOpen(INFO_TXT, SCE_O_RDONLY, 0);
	if (fd < 0) {
		printf("[WARN] Could not open %s (0x%08X)\n", INFO_TXT, fd);
		return;
	}

	static char buf[8192];
	int n = sceIoRead(fd, buf, sizeof(buf) - 1);
	sceIoClose(fd);
	if (n <= 0) {
		printf("[WARN] %s is empty.\n", INFO_TXT);
		return;
	}
	buf[n] = '\0';

	printf("%s\n", buf);
}

int main(int argc, char *argv[]) {
	(void)argc;
	(void)argv;

	psvDebugScreenInit();
	printf("==================================================\n");
	printf("  LinuxOnVita - Hardware & Motion Probe v1.02\n");
	printf("==================================================\n\n");

	sceIoMkdir("ux0:data", 0777);
	sceIoMkdir("ux0:data/clock_probe", 0777);

	int rc = copy_file("app0:clock_probe.skprx", TMP_SKPRX);
	if (rc < 0) {
		printf("[ERROR] Failed to stage clock_probe.skprx: 0x%08X\n", rc);
		goto done;
	}

	SceUID mod = taiLoadStartKernelModule(TMP_SKPRX, 0, NULL, 0);
	if (mod < 0) {
		printf("[WARN] taiLoadStartKernelModule returned 0x%08X\n", mod);
	}

	print_info_file();
	printf("Output saved to:\n  %s\n", INFO_TXT);
	printf("  ux0:data/clock_probe/cdump_*.bin\n");

done:
	printf("\nPress CROSS or START to exit.\n");
	SceCtrlData pad;
	for (;;) {
		sceCtrlPeekBufferPositive(0, &pad, 1);
		if (pad.buttons & (SCE_CTRL_CROSS | SCE_CTRL_START))
			break;
		sceKernelDelayThread(50 * 1000);
	}

	sceKernelExitProcess(0);
	return 0;
}
