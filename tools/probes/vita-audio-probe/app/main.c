/*
 * main.c - LinuxOnVita Audio Hardware Probe (AUDPROBE0 v1.00)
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

#define TMP_SKPRX "ux0:data/audio_probe.skprx"
#define INFO_TXT  "ux0:data/audio_probe/adump_info.txt"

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

static void print_info_summary(void) {
	SceUID fd = sceIoOpen(INFO_TXT, SCE_O_RDONLY, 0);
	if (fd < 0) {
		printf("[WARN] Could not open %s (0x%08X)\n", INFO_TXT, fd);
		return;
	}

	char buf[4096];
	int n = sceIoRead(fd, buf, sizeof(buf) - 1);
	sceIoClose(fd);
	if (n <= 0) {
		printf("[WARN] %s is empty.\n", INFO_TXT);
		return;
	}
	buf[n] = '\0';

	printf("Captured modules:\n");
	char *line = buf;
	while (line && *line) {
		char *nl = strchr(line, '\n');
		if (nl) *nl = '\0';
		if (strncmp(line, "MODULE ", 7) == 0) {
			/* Print concise module name and text_size */
			char mod[64] = {0};
			const char *sp = strchr(line + 7, ' ');
			if (sp) {
				size_t len = (size_t)(sp - (line + 7));
				if (len >= sizeof(mod)) len = sizeof(mod) - 1;
				memcpy(mod, line + 7, len);
			}
			const char *sz = strstr(line, "text_size=");
			if (sz) {
				printf("  [OK] %-18s %.20s\n", mod, sz);
			} else {
				printf("  [OK] %s\n", mod);
			}
		}
		line = nl ? (nl + 1) : NULL;
	}
}

int main(int argc, char *argv[]) {
	(void)argc;
	(void)argv;

	psvDebugScreenInit();
	printf("==================================================\n");
	printf("  LinuxOnVita - Audio Hardware Probe v1.00\n");
	printf("==================================================\n\n");

	sceIoMkdir("ux0:data", 0777);
	sceIoMkdir("ux0:data/audio_probe", 0777);

	int rc = copy_file("app0:audio_probe.skprx", TMP_SKPRX);
	if (rc < 0) {
		printf("[ERROR] Failed to stage audio_probe.skprx: 0x%08X\n", rc);
		goto done;
	}

	printf("Dumping VitaOS audio, codec, AVConfig, and DMA modules...\n");
	tai_module_args_t argg;
	memset(&argg, 0, sizeof(argg));
	argg.size = sizeof(argg);
	argg.pid  = KERNEL_PID;
	SceUID mod = taiLoadStartKernelModuleForUser(TMP_SKPRX, &argg);
	printf("Kernel module result: 0x%08X\n\n", mod);

	sceIoRemove(TMP_SKPRX);
	sceIoSync("ux0:", 0);

	print_info_summary();
	printf("\nSaved dumps to ux0:data/audio_probe/\n");

done:
	printf("\nPress CROSS (X) or START to exit.\n");
	SceCtrlData pad;
	while (1) {
		sceCtrlPeekBufferPositive(0, &pad, 1);
		if (pad.buttons & (SCE_CTRL_CROSS | SCE_CTRL_START)) {
			break;
		}
		sceKernelDelayThread(16 * 1000);
	}

	sceKernelExitProcess(0);
	return 0;
}
