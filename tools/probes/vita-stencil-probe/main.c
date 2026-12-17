/*
 * main.c - VitaOS SceGxm Stencil & ZLS Hardware Word Probe (STNPROBE0)
 *
 * Dumps exact SceGxmDepthStencilSurface control words and SceGxmContext
 * hostMem ISP/MTE state words to ux0:data/stencil_probe.txt.
 */

#include <psp2/ctrl.h>
#include <psp2/gxm.h>
#include <psp2/io/fcntl.h>
#include <psp2/io/stat.h>
#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/sysmem.h>

#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../../../app/debugScreen.h"

#define ALIGN_UP(x, a) (((x) + ((a) - 1)) & ~((a) - 1))
#define LOG_BUF_SIZE   (64 * 1024)
#define HOST_MEM_SIZE  4096
#define HOST_NWORDS    (HOST_MEM_SIZE / 4)

static char g_log_buf[LOG_BUF_SIZE];
static size_t g_log_len = 0;

static void log_printf(const char *fmt, ...)
{
	char line[512];
	va_list ap;
	int n;

	va_start(ap, fmt);
	n = vsnprintf(line, sizeof(line), fmt, ap);
	va_end(ap);
	if (n <= 0)
		return;

	size_t copy_len = (size_t)n;
	if (copy_len >= sizeof(line))
		copy_len = sizeof(line) - 1;
	if (g_log_len + copy_len < sizeof(g_log_buf)) {
		memcpy(g_log_buf + g_log_len, line, copy_len);
		g_log_len += copy_len;
		g_log_buf[g_log_len] = '\0';
	}
}

static void *alloc_gpu_mem(SceSize size, SceGxmMemoryAttribFlags attrib, SceUID *uid_out)
{
	SceSize aligned = ALIGN_UP(size, 4096);
	SceUID uid = sceKernelAllocMemBlock("gxm_mem", SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE,
					    aligned, NULL);
	if (uid < 0)
		return NULL;

	void *base = NULL;
	if (sceKernelGetMemBlockBase(uid, &base) < 0) {
		sceKernelFreeMemBlock(uid);
		return NULL;
	}
	if (sceGxmMapMemory(base, aligned, attrib) < 0) {
		sceKernelFreeMemBlock(uid);
		return NULL;
	}
	memset(base, 0, aligned);
	*uid_out = uid;
	return base;
}

static void free_gpu_mem(SceUID uid, void *base)
{
	if (base)
		sceGxmUnmapMemory(base);
	if (uid >= 0)
		sceKernelFreeMemBlock(uid);
}

static void *alloc_usse_mem(SceSize size, SceUID *uid_out, unsigned int *offset_out)
{
	SceSize aligned = ALIGN_UP(size, 4096);
	SceUID uid = sceKernelAllocMemBlock("gxm_usse", SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE,
					    aligned, NULL);
	if (uid < 0)
		return NULL;

	void *base = NULL;
	if (sceKernelGetMemBlockBase(uid, &base) < 0) {
		sceKernelFreeMemBlock(uid);
		return NULL;
	}
	if (sceGxmMapFragmentUsseMemory(base, aligned, offset_out) < 0) {
		sceKernelFreeMemBlock(uid);
		return NULL;
	}
	memset(base, 0, aligned);
	*uid_out = uid;
	return base;
}

static void free_usse_mem(SceUID uid, void *base)
{
	if (base)
		sceGxmUnmapFragmentUsseMemory(base);
	if (uid >= 0)
		sceKernelFreeMemBlock(uid);
}

static void diff_host_mem(const char *label, const uint32_t *cur, uint32_t *prev, size_t nwords)
{
	int changed = 0;
	log_printf("[%s]\n", label);
	for (size_t i = 0; i < nwords; i++) {
		if (cur[i] != prev[i]) {
			log_printf("  [+0x%03x] 0x%08x -> 0x%08x (xor=0x%08x)\n",
				   (unsigned int)(i * 4), prev[i], cur[i], prev[i] ^ cur[i]);
			prev[i] = cur[i];
			changed = 1;
		}
	}
	if (!changed)
		log_printf("  (no change)\n");
}

static void dump_nonzero_words(const char *label, const uint32_t *buf, size_t nwords)
{
	log_printf("=== %s (non-zero dwords) ===\n", label);
	for (size_t i = 0; i < nwords; i++) {
		if (buf[i] != 0) {
			log_printf("  [+0x%03x] 0x%08x\n", (unsigned int)(i * 4), buf[i]);
		}
	}
}

static void probe_zls_surfaces(void *depthBuf, void *stencilBuf)
{
	static const struct {
		const char *name;
		SceGxmDepthStencilFormat fmt;
		SceGxmDepthStencilSurfaceType type;
	} configs[] = {
		{ "DF32    LINEAR", SCE_GXM_DEPTH_STENCIL_FORMAT_DF32,    SCE_GXM_DEPTH_STENCIL_SURFACE_LINEAR },
		{ "DF32    TILED ", SCE_GXM_DEPTH_STENCIL_FORMAT_DF32,    SCE_GXM_DEPTH_STENCIL_SURFACE_TILED },
		{ "S8      LINEAR", SCE_GXM_DEPTH_STENCIL_FORMAT_S8,      SCE_GXM_DEPTH_STENCIL_SURFACE_LINEAR },
		{ "S8      TILED ", SCE_GXM_DEPTH_STENCIL_FORMAT_S8,      SCE_GXM_DEPTH_STENCIL_SURFACE_TILED },
		{ "DF32_S8 LINEAR", SCE_GXM_DEPTH_STENCIL_FORMAT_DF32_S8, SCE_GXM_DEPTH_STENCIL_SURFACE_LINEAR },
		{ "DF32_S8 TILED ", SCE_GXM_DEPTH_STENCIL_FORMAT_DF32_S8, SCE_GXM_DEPTH_STENCIL_SURFACE_TILED },
		{ "S8D24   LINEAR", SCE_GXM_DEPTH_STENCIL_FORMAT_S8D24,   SCE_GXM_DEPTH_STENCIL_SURFACE_LINEAR },
		{ "S8D24   TILED ", SCE_GXM_DEPTH_STENCIL_FORMAT_S8D24,   SCE_GXM_DEPTH_STENCIL_SURFACE_TILED },
	};

	SceGxmDepthStencilSurface surf;
	log_printf("=== Part 1: SceGxmDepthStencilSurface (stride=256) ===\n");
	for (size_t i = 0; i < sizeof(configs) / sizeof(configs[0]); i++) {
		memset(&surf, 0, sizeof(surf));
		int rc = sceGxmDepthStencilSurfaceInit(&surf, configs[i].fmt, configs[i].type,
						       256, depthBuf, stencilBuf);
		log_printf("  %s rc=0x%08x zlsControl=0x%08x bgCtrl=0x%08x bgDepth=0x%08x\n",
			   configs[i].name, (unsigned int)rc, surf.zlsControl,
			   surf.backgroundControl, *(const uint32_t *)&surf.backgroundDepth);
	}

	memset(&surf, 0, sizeof(surf));
	sceGxmDepthStencilSurfaceInit(&surf, SCE_GXM_DEPTH_STENCIL_FORMAT_DF32_S8,
				      SCE_GXM_DEPTH_STENCIL_SURFACE_LINEAR,
				      256, depthBuf, stencilBuf);
	sceGxmDepthStencilSurfaceSetForceLoadMode(&surf, SCE_GXM_DEPTH_STENCIL_FORCE_LOAD_ENABLED);
	log_printf("  DF32_S8 + ForceLoad            -> zlsControl=0x%08x\n", surf.zlsControl);
	sceGxmDepthStencilSurfaceSetForceLoadMode(&surf, SCE_GXM_DEPTH_STENCIL_FORCE_LOAD_DISABLED);
	sceGxmDepthStencilSurfaceSetForceStoreMode(&surf, SCE_GXM_DEPTH_STENCIL_FORCE_STORE_ENABLED);
	log_printf("  DF32_S8 + ForceStore           -> zlsControl=0x%08x\n", surf.zlsControl);
	sceGxmDepthStencilSurfaceSetForceLoadMode(&surf, SCE_GXM_DEPTH_STENCIL_FORCE_LOAD_ENABLED);
	log_printf("  DF32_S8 + ForceLoad+ForceStore -> zlsControl=0x%08x\n", surf.zlsControl);
	sceGxmDepthStencilSurfaceSetBackgroundStencil(&surf, 0x5A);
	log_printf("  DF32_S8 + bgStencil=0x5A       -> bgCtrl=0x%08x\n", surf.backgroundControl);
	sceGxmDepthStencilSurfaceSetBackgroundStencil(&surf, 0xFF);
	log_printf("  DF32_S8 + bgStencil=0xFF       -> bgCtrl=0x%08x\n", surf.backgroundControl);
	sceGxmDepthStencilSurfaceSetBackgroundDepth(&surf, 0.5f);
	log_printf("  DF32_S8 + bgDepth=0.5f         -> bgDepth=0x%08x\n\n",
		   *(const uint32_t *)&surf.backgroundDepth);
}

int main(int argc, char *argv[])
{
	(void)argc;
	(void)argv;

	psvDebugScreenInit();
	psvDebugScreenPrintf("==================================================\n");
	psvDebugScreenPrintf("  LinuxOnVita - SceGxm Stencil & ZLS Probe v1.00\n");
	psvDebugScreenPrintf("==================================================\n\n");

	SceGxmInitializeParams initParams;
	memset(&initParams, 0, sizeof(initParams));
	initParams.flags = 0;
	initParams.displayQueueMaxPendingCount = 2;
	initParams.displayQueueCallback = NULL;
	initParams.displayQueueCallbackDataSize = 0;
	initParams.parameterBufferSize = 1024 * 1024;

	int rc = sceGxmInitialize(&initParams);
	psvDebugScreenPrintf("sceGxmInitialize: 0x%08X\n", rc);
	log_printf("sceGxmInitialize: 0x%08X\n\n", (unsigned int)rc);
	if (rc < 0)
		goto save_and_exit;

	SceUID depthUid = -1, stencilUid = -1;
	void *depthBuf = alloc_gpu_mem(64 * 1024, SCE_GXM_MEMORY_ATTRIB_RW, &depthUid);
	void *stencilBuf = alloc_gpu_mem(64 * 1024, SCE_GXM_MEMORY_ATTRIB_RW, &stencilUid);
	if (!depthBuf || !stencilBuf) {
		psvDebugScreenPrintf("Failed to allocate depth/stencil GPU buffers\n");
		goto term_gxm;
	}

	probe_zls_surfaces(depthBuf, stencilBuf);

	SceUID vdmUid = -1, vtxUid = -1, fragUid = -1, usseUid = -1;
	unsigned int usseOffset = 0;
	void *hostMem = malloc(HOST_MEM_SIZE);
	uint32_t *prevMem = malloc(HOST_MEM_SIZE);
	void *vdmRing = alloc_gpu_mem(64 * 1024, SCE_GXM_MEMORY_ATTRIB_READ, &vdmUid);
	void *vtxRing = alloc_gpu_mem(64 * 1024, SCE_GXM_MEMORY_ATTRIB_READ, &vtxUid);
	void *fragRing = alloc_gpu_mem(64 * 1024, SCE_GXM_MEMORY_ATTRIB_READ, &fragUid);
	void *usseRing = alloc_usse_mem(64 * 1024, &usseUid, &usseOffset);

	if (!hostMem || !prevMem || !vdmRing || !vtxRing || !fragRing || !usseRing) {
		psvDebugScreenPrintf("Failed to allocate SceGxmContext rings\n");
		goto cleanup_mem;
	}
	memset(hostMem, 0, HOST_MEM_SIZE);
	memset(prevMem, 0, HOST_MEM_SIZE);

	SceGxmContextParams ctxParams;
	memset(&ctxParams, 0, sizeof(ctxParams));
	ctxParams.hostMem = hostMem;
	ctxParams.hostMemSize = HOST_MEM_SIZE;
	ctxParams.vdmRingBufferMem = vdmRing;
	ctxParams.vdmRingBufferMemSize = 64 * 1024;
	ctxParams.vertexRingBufferMem = vtxRing;
	ctxParams.vertexRingBufferMemSize = 64 * 1024;
	ctxParams.fragmentRingBufferMem = fragRing;
	ctxParams.fragmentRingBufferMemSize = 64 * 1024;
	ctxParams.fragmentUsseRingBufferMem = usseRing;
	ctxParams.fragmentUsseRingBufferMemSize = 64 * 1024;
	ctxParams.fragmentUsseRingBufferOffset = usseOffset;

	SceGxmContext *ctx = NULL;
	rc = sceGxmCreateContext(&ctxParams, &ctx);
	psvDebugScreenPrintf("sceGxmCreateContext: 0x%08X\n", rc);
	log_printf("sceGxmCreateContext: 0x%08X\n\n", (unsigned int)rc);
	if (rc < 0 || !ctx)
		goto cleanup_mem;

	const uint32_t *cur = (const uint32_t *)hostMem;
	dump_nonzero_words("Initial SceGxmContext hostMem", cur, 512);
	memcpy(prevMem, cur, HOST_MEM_SIZE);

	log_printf("\n=== Part 2: Per-Call hostMem Diffs ===\n");

	sceGxmSetFrontDepthFunc(ctx, SCE_GXM_DEPTH_FUNC_ALWAYS);
	diff_host_mem("DepthFunc=ALWAYS", cur, prevMem, 512);
	sceGxmSetFrontDepthFunc(ctx, SCE_GXM_DEPTH_FUNC_LESS_EQUAL);
	diff_host_mem("DepthFunc=LESS_EQUAL", cur, prevMem, 512);
	sceGxmSetFrontDepthFunc(ctx, SCE_GXM_DEPTH_FUNC_NEVER);
	diff_host_mem("DepthFunc=NEVER", cur, prevMem, 512);
	sceGxmSetFrontDepthFunc(ctx, SCE_GXM_DEPTH_FUNC_ALWAYS);
	diff_host_mem("DepthFunc=ALWAYS(restore)", cur, prevMem, 512);

	sceGxmSetFrontDepthWriteEnable(ctx, SCE_GXM_DEPTH_WRITE_DISABLED);
	diff_host_mem("DepthWrite=DISABLED", cur, prevMem, 512);
	sceGxmSetFrontDepthWriteEnable(ctx, SCE_GXM_DEPTH_WRITE_ENABLED);
	diff_host_mem("DepthWrite=ENABLED", cur, prevMem, 512);

	sceGxmSetFrontFragmentProgramEnable(ctx, SCE_GXM_FRAGMENT_PROGRAM_DISABLED);
	diff_host_mem("FragProg=DISABLED", cur, prevMem, 512);
	sceGxmSetFrontFragmentProgramEnable(ctx, SCE_GXM_FRAGMENT_PROGRAM_ENABLED);
	diff_host_mem("FragProg=ENABLED", cur, prevMem, 512);

	sceGxmSetFrontStencilRef(ctx, 0x00);
	diff_host_mem("StencilRef=0x00", cur, prevMem, 512);
	sceGxmSetFrontStencilRef(ctx, 0x5A);
	diff_host_mem("StencilRef=0x5A", cur, prevMem, 512);
	sceGxmSetFrontStencilRef(ctx, 0xFF);
	diff_host_mem("StencilRef=0xFF", cur, prevMem, 512);
	sceGxmSetFrontStencilRef(ctx, 0x00);
	diff_host_mem("StencilRef=0x00(restore)", cur, prevMem, 512);

	sceGxmSetFrontStencilFunc(ctx, SCE_GXM_STENCIL_FUNC_ALWAYS,
				  SCE_GXM_STENCIL_OP_KEEP, SCE_GXM_STENCIL_OP_KEEP,
				  SCE_GXM_STENCIL_OP_KEEP, 0xFF, 0x00);
	diff_host_mem("StencilFunc=ALWAYS,KEEP,KEEP,KEEP,cmp=FF,wr=00", cur, prevMem, 512);

	static const struct { const char *name; SceGxmStencilFunc val; } sfuncs[] = {
		{ "FUNC_NEVER",         SCE_GXM_STENCIL_FUNC_NEVER },
		{ "FUNC_LESS",          SCE_GXM_STENCIL_FUNC_LESS },
		{ "FUNC_EQUAL",         SCE_GXM_STENCIL_FUNC_EQUAL },
		{ "FUNC_LESS_EQUAL",    SCE_GXM_STENCIL_FUNC_LESS_EQUAL },
		{ "FUNC_GREATER",       SCE_GXM_STENCIL_FUNC_GREATER },
		{ "FUNC_NOT_EQUAL",     SCE_GXM_STENCIL_FUNC_NOT_EQUAL },
		{ "FUNC_GREATER_EQUAL", SCE_GXM_STENCIL_FUNC_GREATER_EQUAL },
		{ "FUNC_ALWAYS",        SCE_GXM_STENCIL_FUNC_ALWAYS },
	};
	for (size_t i = 0; i < sizeof(sfuncs) / sizeof(sfuncs[0]); i++) {
		sceGxmSetFrontStencilFunc(ctx, sfuncs[i].val,
					  SCE_GXM_STENCIL_OP_KEEP, SCE_GXM_STENCIL_OP_KEEP,
					  SCE_GXM_STENCIL_OP_KEEP, 0xFF, 0x00);
		diff_host_mem(sfuncs[i].name, cur, prevMem, 512);
	}

	static const struct { const char *name; SceGxmStencilOp val; } sops[] = {
		{ "ZERO",      SCE_GXM_STENCIL_OP_ZERO },
		{ "REPLACE",   SCE_GXM_STENCIL_OP_REPLACE },
		{ "INCR",      SCE_GXM_STENCIL_OP_INCR },
		{ "DECR",      SCE_GXM_STENCIL_OP_DECR },
		{ "INVERT",    SCE_GXM_STENCIL_OP_INVERT },
		{ "INCR_WRAP", SCE_GXM_STENCIL_OP_INCR_WRAP },
		{ "DECR_WRAP", SCE_GXM_STENCIL_OP_DECR_WRAP },
		{ "KEEP",      SCE_GXM_STENCIL_OP_KEEP },
	};
	for (size_t i = 0; i < sizeof(sops) / sizeof(sops[0]); i++) {
		char lbl[64];
		snprintf(lbl, sizeof(lbl), "sfail=%s", sops[i].name);
		sceGxmSetFrontStencilFunc(ctx, SCE_GXM_STENCIL_FUNC_ALWAYS,
					  sops[i].val, SCE_GXM_STENCIL_OP_KEEP,
					  SCE_GXM_STENCIL_OP_KEEP, 0xFF, 0x00);
		diff_host_mem(lbl, cur, prevMem, 512);
	}

	static const struct { const char *name; SceGxmStencilOp val; } dpfs[] = {
		{ "ZERO",      SCE_GXM_STENCIL_OP_ZERO },
		{ "REPLACE",   SCE_GXM_STENCIL_OP_REPLACE },
		{ "DECR_WRAP", SCE_GXM_STENCIL_OP_DECR_WRAP },
		{ "KEEP",      SCE_GXM_STENCIL_OP_KEEP },
	};
	for (size_t i = 0; i < sizeof(dpfs) / sizeof(dpfs[0]); i++) {
		char lbl[64];
		snprintf(lbl, sizeof(lbl), "dpfail=%s", dpfs[i].name);
		sceGxmSetFrontStencilFunc(ctx, SCE_GXM_STENCIL_FUNC_ALWAYS,
					  SCE_GXM_STENCIL_OP_KEEP, dpfs[i].val,
					  SCE_GXM_STENCIL_OP_KEEP, 0xFF, 0x00);
		diff_host_mem(lbl, cur, prevMem, 512);
	}

	for (size_t i = 0; i < sizeof(sops) / sizeof(sops[0]); i++) {
		char lbl[64];
		snprintf(lbl, sizeof(lbl), "dppass=%s", sops[i].name);
		sceGxmSetFrontStencilFunc(ctx, SCE_GXM_STENCIL_FUNC_ALWAYS,
					  SCE_GXM_STENCIL_OP_KEEP, SCE_GXM_STENCIL_OP_KEEP,
					  sops[i].val, 0xFF, 0x00);
		diff_host_mem(lbl, cur, prevMem, 512);
	}

	static const unsigned char masks[4] = { 0x00, 0x55, 0xAA, 0xFF };
	for (size_t i = 0; i < 4; i++) {
		char lbl[64];
		snprintf(lbl, sizeof(lbl), "cmpMask=0x%02x", masks[i]);
		sceGxmSetFrontStencilFunc(ctx, SCE_GXM_STENCIL_FUNC_ALWAYS,
					  SCE_GXM_STENCIL_OP_KEEP, SCE_GXM_STENCIL_OP_KEEP,
					  SCE_GXM_STENCIL_OP_KEEP, masks[i], 0x00);
		diff_host_mem(lbl, cur, prevMem, 512);
	}

	static const unsigned char wmasks[5] = { 0x00, 0x33, 0xCC, 0xFF, 0x00 };
	for (size_t i = 0; i < 5; i++) {
		char lbl[64];
		snprintf(lbl, sizeof(lbl), "writeMask=0x%02x", wmasks[i]);
		sceGxmSetFrontStencilFunc(ctx, SCE_GXM_STENCIL_FUNC_ALWAYS,
					  SCE_GXM_STENCIL_OP_KEEP, SCE_GXM_STENCIL_OP_KEEP,
					  SCE_GXM_STENCIL_OP_KEEP, 0xFF, wmasks[i]);
		diff_host_mem(lbl, cur, prevMem, 512);
	}

	sceGxmSetTwoSidedEnable(ctx, SCE_GXM_TWO_SIDED_ENABLED);
	diff_host_mem("TwoSided=ENABLED", cur, prevMem, 512);
	sceGxmSetBackStencilFunc(ctx, SCE_GXM_STENCIL_FUNC_EQUAL,
				 SCE_GXM_STENCIL_OP_ZERO, SCE_GXM_STENCIL_OP_INCR,
				 SCE_GXM_STENCIL_OP_REPLACE, 0xA5, 0x5A);
	diff_host_mem("BackStencilFunc=EQUAL,ZERO,INCR,REPLACE,A5,5A", cur, prevMem, 512);
	sceGxmSetBackStencilRef(ctx, 0xC3);
	diff_host_mem("BackStencilRef=0xC3", cur, prevMem, 512);
	sceGxmSetTwoSidedEnable(ctx, SCE_GXM_TWO_SIDED_DISABLED);
	diff_host_mem("TwoSided=DISABLED", cur, prevMem, 512);

	sceGxmSetFrontDepthBias(ctx, 1, 2);
	diff_host_mem("DepthBias=(1,2)", cur, prevMem, 512);
	sceGxmSetFrontDepthBias(ctx, 0, 0);
	diff_host_mem("DepthBias=(0,0)", cur, prevMem, 512);

	sceGxmSetFrontVisibilityTestEnable(ctx, SCE_GXM_VISIBILITY_TEST_ENABLED);
	diff_host_mem("VisTest=ENABLED", cur, prevMem, 512);
	sceGxmSetFrontVisibilityTestEnable(ctx, SCE_GXM_VISIBILITY_TEST_DISABLED);
	diff_host_mem("VisTest=DISABLED", cur, prevMem, 512);

	sceGxmSetFrontStencilFunc(ctx, SCE_GXM_STENCIL_FUNC_EQUAL,
				 SCE_GXM_STENCIL_OP_KEEP, SCE_GXM_STENCIL_OP_KEEP,
				 SCE_GXM_STENCIL_OP_REPLACE, 0xA5, 0x5A);
	sceGxmSetFrontStencilRef(ctx, 0x3C);
	dump_nonzero_words("Part 3: Stencil EQUAL/KEEP/KEEP/REP cmp=A5 wr=5A ref=3C", cur, 512);

	sceGxmDestroyContext(ctx);

cleanup_mem:
	free_usse_mem(usseUid, usseRing);
	free_gpu_mem(fragUid, fragRing);
	free_gpu_mem(vtxUid, vtxRing);
	free_gpu_mem(vdmUid, vdmRing);
	free(prevMem);
	free(hostMem);
	free_gpu_mem(stencilUid, stencilBuf);
	free_gpu_mem(depthUid, depthBuf);

term_gxm:
	sceGxmTerminate();

save_and_exit:
	sceIoMkdir("ux0:data", 0777);
	SceUID out = sceIoOpen("ux0:data/stencil_probe.txt",
			       SCE_O_WRONLY | SCE_O_CREAT | SCE_O_TRUNC, 0777);
	if (out >= 0) {
		sceIoWrite(out, g_log_buf, g_log_len);
		sceIoClose(out);
		sceIoSync("ux0:", 0);
		psvDebugScreenPrintf("\nSaved %u bytes to ux0:data/stencil_probe.txt\n",
				     (unsigned int)g_log_len);
	} else {
		psvDebugScreenPrintf("\n[ERROR] Failed to write ux0:data/stencil_probe.txt: 0x%08X\n",
				     (unsigned int)out);
	}

	psvDebugScreenPrintf("\nPress CROSS (X) or START to exit.\n");
	SceCtrlData pad;
	while (1) {
		sceCtrlPeekBufferPositive(0, &pad, 1);
		if (pad.buttons & (SCE_CTRL_CROSS | SCE_CTRL_START))
			break;
		sceKernelDelayThread(16 * 1000);
	}

	sceKernelExitProcess(0);
	return 0;
}
