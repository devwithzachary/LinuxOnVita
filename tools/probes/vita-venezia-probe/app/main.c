/*
 * main.c - LinuxOnVita Toshiba Venezia DSP Probe (VNZPRB000 v1.00)
 */

#include <psp2/ctrl.h>
#include <psp2/io/fcntl.h>
#include <psp2/io/stat.h>
#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/sysmem.h>
#include <psp2/sysmodule.h>
#include <psp2/videodec.h>
#include <taihen.h>

#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "../../../../app/debugScreen.h"

#define printf psvDebugScreenPrintf

#define TMP_SKPRX "ux0:data/venezia_probe.skprx"
#define INFO_TXT  "ux0:data/venezia_probe/venezia_info.txt"
#define USER_TXT  "ux0:data/venezia_probe/user_info.txt"

static SceUID g_user_fd = -1;

static void ulog(const char *fmt, ...) {
	char buf[320];
	va_list ap;
	va_start(ap, fmt);
	int n = vsnprintf(buf, sizeof(buf), fmt, ap);
	va_end(ap);
	if (n < 0)
		return;
	printf("%s", buf);
	if (g_user_fd >= 0) {
		size_t len = (n < (int)sizeof(buf)) ? (size_t)n : sizeof(buf) - 1;
		sceIoWrite(g_user_fd, buf, len);
	}
}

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

static void log_user_module(const char *name) {
	tai_module_info_t tinfo;
	memset(&tinfo, 0, sizeof(tinfo));
	tinfo.size = sizeof(tinfo);

	int rc = taiGetModuleInfo(name, &tinfo);
	if (rc < 0) {
		ulog("  [%s] taiGetModuleInfo failed: 0x%08X\n", name, rc);
		return;
	}

	ulog("  USER %s: modid=0x%08X nid=0x%08lX exports=[0x%08lX..0x%08lX]\n",
	     name, tinfo.modid, (unsigned long)tinfo.module_nid,
	     (unsigned long)tinfo.exports_start, (unsigned long)tinfo.exports_end);
}

int main(int argc, char *argv[]) {
	(void)argc;
	(void)argv;

	psvDebugScreenInit();
	printf("==================================================\n");
	printf("  LinuxOnVita - Venezia DSP Probe v1.00\n");
	printf("==================================================\n\n");

	sceIoMkdir("ux0:data", 0777);
	sceIoMkdir("ux0:data/venezia_probe", 0777);

	g_user_fd = sceIoOpen(USER_TXT, SCE_O_WRONLY | SCE_O_CREAT | SCE_O_TRUNC, 0777);
	ulog("LinuxOnVita Venezia DSP Probe v1.00 (userland)\n\n");

	int rc = copy_file("app0:venezia_probe.skprx", TMP_SKPRX);
	if (rc < 0) {
		ulog("[ERROR] Failed to stage venezia_probe.skprx: 0x%08X\n", rc);
		goto done;
	}

	/* Step 1: Idle snapshot before loading H.264 decoder */
	ulog("[1/4] Capturing idle Pervasive snapshot...\n");
	SceUID mod = taiLoadStartKernelModule(TMP_SKPRX, 5, "idle", 0);
	ulog("  idle pass rc=0x%08X\n", mod);

	/* Step 2: Wake Venezia via VitaOS hardware H.264 decoder */
	ulog("[2/4] Initializing HW AVC decoder (960x544, 4 refs)...\n");
	int avc_loaded = 0;
	int vdec_inited = 0;
	int dec_created = 0;
	SceUID fb_uid = -1;
	SceAvcdecCtrl ctrl;
	memset(&ctrl, 0, sizeof(ctrl));

	int lrc = sceSysmoduleLoadModule(SCE_SYSMODULE_AVCDEC);
	ulog("  sceSysmoduleLoadModule(AVCDEC) = 0x%08X\n", lrc);
	if (lrc >= 0)
		avc_loaded = 1;

	SceVideodecQueryInitInfoHwAvcdec init;
	memset(&init, 0, sizeof(init));
	init.size = sizeof(init);
	init.horizontal = 960;
	init.vertical = 544;
	init.numOfRefFrames = 4;
	init.numOfStreams = 1;

	int irc = sceVideodecInitLibrary(SCE_VIDEODEC_TYPE_HW_AVCDEC, &init);
	ulog("  sceVideodecInitLibrary = 0x%08X\n", irc);
	if (irc >= 0) {
		vdec_inited = 1;

		SceAvcdecQueryDecoderInfo q;
		SceAvcdecDecoderInfo dinfo;
		memset(&q, 0, sizeof(q));
		memset(&dinfo, 0, sizeof(dinfo));
		q.horizontal = 960;
		q.vertical = 544;
		q.numOfRefFrames = 4;

		int qrc = sceAvcdecQueryDecoderMemSize(SCE_VIDEODEC_TYPE_HW_AVCDEC, &q, &dinfo);
		ulog("  sceAvcdecQueryDecoderMemSize = 0x%08X (frameMemSize=0x%08lX)\n",
		     qrc, (unsigned long)dinfo.frameMemSize);

		if (qrc >= 0 && dinfo.frameMemSize > 0) {
			uint32_t alloc_sz = (dinfo.frameMemSize + 0xFFFFFU) & ~0xFFFFFU;
			fb_uid = sceKernelAllocMemBlock("vnz_fb",
			                                SCE_KERNEL_MEMBLOCK_TYPE_USER_MAIN_PHYCONT_NC_RW,
			                                alloc_sz, NULL);
			ulog("  sceKernelAllocMemBlock(0x%08lX) = 0x%08X\n",
			     (unsigned long)alloc_sz, fb_uid);
			if (fb_uid >= 0) {
				void *fb_base = NULL;
				int brc = sceKernelGetMemBlockBase(fb_uid, &fb_base);
				ulog("  sceKernelGetMemBlockBase = 0x%08X (base=%p)\n", brc, fb_base);
				if (brc >= 0 && fb_base) {
					ctrl.frameBuf.pBuf = fb_base;
					ctrl.frameBuf.size = dinfo.frameMemSize;
					int crc = sceAvcdecCreateDecoder(SCE_VIDEODEC_TYPE_HW_AVCDEC, &ctrl, &q);
					ulog("  sceAvcdecCreateDecoder = 0x%08X (handle=0x%08lX)\n",
					     crc, (unsigned long)ctrl.handle);
					if (crc >= 0)
						dec_created = 1;
				}
			}
		}
	}

	ulog("\nUserland modules:\n");
	log_user_module("SceVideodec");
	log_user_module("SceAvcodecUser");
	log_user_module("SceCodecEngineWrapper");

	/* Step 3: Active snapshot + dir listings + kernel module dumps */
	ulog("\n[3/4] Capturing active snapshot & dumping modules...\n");
	mod = taiLoadStartKernelModule(TMP_SKPRX, 7, "active", 0);
	ulog("  active pass rc=0x%08X\n", mod);

	/* Step 4: Clean teardown */
	ulog("[4/4] Cleaning up decoder resources...\n");
	if (dec_created) {
		int drc = sceAvcdecDeleteDecoder(&ctrl);
		ulog("  sceAvcdecDeleteDecoder = 0x%08X\n", drc);
	}
	if (fb_uid >= 0) {
		sceKernelFreeMemBlock(fb_uid);
	}
	if (vdec_inited) {
		int trc = sceVideodecTermLibrary(SCE_VIDEODEC_TYPE_HW_AVCDEC);
		ulog("  sceVideodecTermLibrary = 0x%08X\n", trc);
	}
	if (avc_loaded) {
		int urc = sceSysmoduleUnloadModule(SCE_SYSMODULE_AVCDEC);
		ulog("  sceSysmoduleUnloadModule(AVCDEC) = 0x%08X\n", urc);
	}

done:
	if (g_user_fd >= 0) {
		sceIoClose(g_user_fd);
		g_user_fd = -1;
	}

	printf("\nOutput saved to:\n");
	printf("  %s\n", INFO_TXT);
	printf("  %s\n", USER_TXT);
	printf("  ux0:data/venezia_probe/vdump_*.bin\n");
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
