/*
 * venezia_probe.c - Read-Only Toshiba Venezia DSP & Codec Probe (v1.00)
 *
 * Strictly read-only: captures idle vs active VitaOS clocks, Syscon 0x0883
 * PMIC status, and Pervasive BaseClk / Reset / Gate MMIO ranges via
 * SCE_KERNEL_MEMBLOCK_TYPE_KERNEL_IO_SO_R (never touches gated Venezia MMIO).
 * On the active pass, also lists os0:kd and vs0:sys/external and dumps the
 * in-RAM .text/.rodata segments of Venezia/Codec/Avcodec/FwLoader kernel
 * modules to ux0:data/venezia_probe/.
 */

#include <psp2kern/kernel/modulemgr.h>
#include <psp2kern/kernel/sysmem.h>
#include <psp2kern/kernel/syscon.h>
#include <psp2kern/power.h>
#include <psp2kern/io/fcntl.h>
#include <psp2kern/io/stat.h>
#include <psp2kern/io/dirent.h>
#include <psp2kern/kernel/sysclib.h>
#include <taihen.h>
#include <stdint.h>
#include <string.h>

/* Keep all large buffers static to stay within the 4 KB kernel stack. */
static char g_line[320];
static char g_out_path[160];
static uint8_t g_chunk[1024];
static SceIoDirent g_dirent;

static void log_str(SceUID fd, const char *s) {
	if (fd >= 0 && s) {
		ksceIoWrite(fd, s, strlen(s));
	}
}

__attribute__((noinline))
static void dump_power_and_clocks(SceUID fd) {
	uint8_t pwr[16];
	memset(pwr, 0, sizeof(pwr));

	int arm_mhz  = kscePowerGetArmClockFrequency();
	int bus_mhz  = kscePowerGetBusClockFrequency();
	int sys_mhz  = kscePowerGetSysClockFrequency();
	int xbar_mhz = kscePowerGetGpuXbarClockFrequency();
	snprintf(g_line, sizeof(g_line),
	         "Clocks (MHz): ARM=%d BUS=%d SYS=%d GPU_XBAR=%d\n",
	         arm_mhz, bus_mhz, sys_mhz, xbar_mhz);
	log_str(fd, g_line);

	int rc = ksceSysconReadCommand(0x0883, pwr, 8);
	snprintf(g_line, sizeof(g_line),
	         "Syscon 0x0883 (rc=0x%08X): %02X %02X %02X %02X %02X %02X %02X %02X\n",
	         rc, pwr[0], pwr[1], pwr[2], pwr[3], pwr[4], pwr[5], pwr[6], pwr[7]);
	log_str(fd, g_line);
}

__attribute__((noinline))
static void dump_mmio_ro(SceUID fd, const char *label, uint32_t paddr,
                         uint32_t map_size, uint32_t dump_offset, uint32_t dump_bytes) {
	SceKernelAllocMemBlockKernelOpt opt;
	memset(&opt, 0, sizeof(opt));
	opt.size  = sizeof(opt);
	opt.attr  = SCE_KERNEL_ALLOC_MEMBLOCK_ATTR_HAS_PADDR;
	opt.paddr = paddr;

	SceUID uid = ksceKernelAllocMemBlock("vnz_ro",
	                                     SCE_KERNEL_MEMBLOCK_TYPE_KERNEL_IO_SO_R,
	                                     map_size, &opt);
	if (uid < 0) {
		snprintf(g_line, sizeof(g_line), "\n[%s] map 0x%08lX failed: 0x%08X\n",
		         label, (unsigned long)paddr, uid);
		log_str(fd, g_line);
		return;
	}

	void *base = NULL;
	int rc = ksceKernelGetMemBlockBase(uid, &base);
	if (rc < 0 || !base) {
		snprintf(g_line, sizeof(g_line), "\n[%s] getbase 0x%08lX failed: 0x%08X\n",
		         label, (unsigned long)paddr, rc);
		log_str(fd, g_line);
		ksceKernelFreeMemBlock(uid);
		return;
	}

	snprintf(g_line, sizeof(g_line), "\n=== %s (PA 0x%08lX + 0x%04lX) ===\n",
	         label, (unsigned long)paddr, (unsigned long)dump_offset);
	log_str(fd, g_line);

	volatile const uint32_t *regs = (volatile const uint32_t *)((const uint8_t *)base + dump_offset);
	uint32_t words = dump_bytes / 4;
	for (uint32_t i = 0; i < words; i += 4) {
		uint32_t off = dump_offset + i * 4;
		uint32_t v0 = regs[i + 0];
		uint32_t v1 = (i + 1 < words) ? regs[i + 1] : 0;
		uint32_t v2 = (i + 2 < words) ? regs[i + 2] : 0;
		uint32_t v3 = (i + 3 < words) ? regs[i + 3] : 0;
		snprintf(g_line, sizeof(g_line), "+0x%04lX: %08lX %08lX %08lX %08lX\n",
		         (unsigned long)off,
		         (unsigned long)v0, (unsigned long)v1,
		         (unsigned long)v2, (unsigned long)v3);
		log_str(fd, g_line);
	}

	ksceKernelFreeMemBlock(uid);
}

__attribute__((noinline))
static void dump_dir_list(SceUID fd, const char *dir_path) {
	snprintf(g_line, sizeof(g_line), "\n=== DIR %s ===\n", dir_path);
	log_str(fd, g_line);

	SceUID dfd = ksceIoDopen(dir_path);
	if (dfd < 0) {
		snprintf(g_line, sizeof(g_line), "[%s] ksceIoDopen failed: 0x%08X\n",
		         dir_path, dfd);
		log_str(fd, g_line);
		return;
	}

	int count = 0;
	for (;;) {
		memset(&g_dirent, 0, sizeof(g_dirent));
		int res = ksceIoDread(dfd, &g_dirent);
		if (res <= 0)
			break;
		snprintf(g_line, sizeof(g_line), "  %-40s %llu bytes\n",
		         g_dirent.d_name,
		         (unsigned long long)g_dirent.d_stat.st_size);
		log_str(fd, g_line);
		count++;
	}

	ksceIoDclose(dfd);
	snprintf(g_line, sizeof(g_line), "(%d entries)\n", count);
	log_str(fd, g_line);
}

__attribute__((noinline))
static void dump_kernel_module_text(SceUID info_fd, const char *modname) {
	tai_module_info_t tinfo;
	memset(&tinfo, 0, sizeof(tinfo));
	tinfo.size = sizeof(tinfo);

	int rc = taiGetModuleInfoForKernel(KERNEL_PID, modname, &tinfo);
	if (rc < 0) {
		snprintf(g_line, sizeof(g_line), "[%s] taiGetModuleInfoForKernel failed: 0x%08X\n",
		         modname, rc);
		log_str(info_fd, g_line);
		return;
	}

	SceUID mb = ksceKernelFindMemBlockByAddr((const void *)tinfo.exports_start, 0);
	if (mb < 0) {
		snprintf(g_line, sizeof(g_line), "[%s] FindMemBlock(0x%08lX) failed: 0x%08X\n",
		         modname, (unsigned long)tinfo.exports_start, mb);
		log_str(info_fd, g_line);
		return;
	}

	void *base = NULL;
	SceSize map_size = 0;
	int b_rc = ksceKernelGetMemBlockBase(mb, &base);
	int s_rc = ksceKernelGetMemBlockAllocMapSize(mb, &map_size);
	if (b_rc < 0 || s_rc < 0 || !base || map_size == 0) {
		snprintf(g_line, sizeof(g_line),
		         "[%s] GetBase/Size failed: b=0x%08X s=0x%08X base=%p sz=0x%X\n",
		         modname, b_rc, s_rc, base, map_size);
		log_str(info_fd, g_line);
		return;
	}

	snprintf(g_out_path, sizeof(g_out_path), "ux0:data/venezia_probe/vdump_%s.bin", modname);
	SceUID bfd = ksceIoOpen(g_out_path, SCE_O_WRONLY | SCE_O_CREAT | SCE_O_TRUNC, 0777);
	if (bfd < 0) {
		snprintf(g_line, sizeof(g_line), "[%s] open %s failed: 0x%08X\n",
		         modname, g_out_path, bfd);
		log_str(info_fd, g_line);
		return;
	}

	uint32_t written = 0;
	while (written < map_size) {
		uint32_t n = map_size - written;
		if (n > sizeof(g_chunk))
			n = sizeof(g_chunk);
		memcpy(g_chunk, (const uint8_t *)base + written, n);
		int w = ksceIoWrite(bfd, g_chunk, n);
		if (w <= 0)
			break;
		written += (uint32_t)w;
	}
	ksceIoClose(bfd);

	snprintf(g_line, sizeof(g_line),
	         "MODULE %s: modid=0x%08X nid=0x%08lX text_base=0x%08lX text_size=0x%08lX (wrote=0x%08lX) "
	         "exports=[0x%08lX..0x%08lX] imports=[0x%08lX..0x%08lX]\n",
	         modname, tinfo.modid, (unsigned long)tinfo.module_nid,
	         (unsigned long)(uintptr_t)base, (unsigned long)map_size, (unsigned long)written,
	         (unsigned long)tinfo.exports_start, (unsigned long)tinfo.exports_end,
	         (unsigned long)tinfo.imports_start, (unsigned long)tinfo.imports_end);
	log_str(info_fd, g_line);
}

void _start() __attribute__((weak, alias("module_start")));

int module_start(SceSize argc, const void *args) {
	int is_idle = (argc >= 4 && args && memcmp(args, "idle", 4) == 0);

	ksceIoMkdir("ux0:data", 0777);
	ksceIoMkdir("ux0:data/venezia_probe", 0777);

	int flags = SCE_O_WRONLY | SCE_O_CREAT | (is_idle ? SCE_O_TRUNC : SCE_O_APPEND);
	SceUID fd = ksceIoOpen("ux0:data/venezia_probe/venezia_info.txt", flags, 0777);
	if (fd < 0)
		return SCE_KERNEL_START_NO_RESIDENT;

	if (is_idle) {
		log_str(fd, "LinuxOnVita Read-Only Venezia DSP Probe v1.00\n\n");
		log_str(fd, "=== [IDLE SNAPSHOT] ===\n");
	} else {
		log_str(fd, "\n=== [ACTIVE SNAPSHOT] ===\n");
	}

	dump_power_and_clocks(fd);
	dump_mmio_ro(fd, "Pervasive BaseClk", 0xE3103000UL, 0x1000, 0x000, 0x64);
	dump_mmio_ro(fd, "Pervasive Reset",   0xE3101000UL, 0x1000, 0x000, 0x180);
	dump_mmio_ro(fd, "Pervasive Gate",    0xE3102000UL, 0x1000, 0x000, 0x180);

	if (!is_idle) {
		dump_dir_list(fd, "os0:kd");
		dump_dir_list(fd, "vs0:sys/external");

		log_str(fd, "\n=== KERNEL MODULES ===\n");
		static const char * const mods[] = {
			"SceCodecEngine",
			"SceCodecEngineWrapper",
			"SceAvcodec",
			"SceAvcodecUser",
			"SceVideodec",
			"SceVenezia",
			"SceVeneziaImage",
			"SceVnz",
			"SceVip",
			"SceSblFwLoader",
			"SceSblSsMgr",
			"SceSblSmComm",
			"SceSblPostSsMgr",
			"SceCodec",
			"SceAvPlayer",
		};
		for (unsigned int i = 0; i < sizeof(mods) / sizeof(mods[0]); i++) {
			dump_kernel_module_text(fd, mods[i]);
		}
	}

	ksceIoClose(fd);
	return SCE_KERNEL_START_NO_RESIDENT;
}

int module_stop(SceSize argc, const void *args) {
	(void)argc;
	(void)args;
	return SCE_KERNEL_STOP_SUCCESS;
}
