/*
 * clock_probe.c - Read-Only VitaOS Clock, Motion, USB & Silicon Probe (v1.02)
 *
 * Strictly read-only: queries live VitaOS clocks, Cortex-A9 MIDR/ACTLR,
 * TrustZone SMC 0x114(1,0)/(3,0), Elmo PMIC power status (Syscon 0x0883 via
 * ksceSysconReadCommand), Pervasive BaseClk / Reset / Gate & GPIO0 via
 * SCE_KERNEL_MEMBLOCK_TYPE_KERNEL_IO_SO_R, and dumps in-RAM .text/.rodata
 * segments of SceMotionDev, SceUdcd, and SceUsbServ to ux0:data/clock_probe/.
 */

#include <psp2kern/kernel/modulemgr.h>
#include <psp2kern/kernel/sysmem.h>
#include <psp2kern/kernel/syscon.h>
#include <psp2kern/power.h>
#include <psp2kern/io/fcntl.h>
#include <psp2kern/io/stat.h>
#include <psp2kern/kernel/sysclib.h>
#include <taihen.h>
#include <stdint.h>
#include <string.h>

static char g_line[320];
static char g_out_path[160];
static uint8_t g_chunk[1024];

static void log_str(SceUID fd, const char *s) {
	if (fd >= 0 && s) {
		ksceIoWrite(fd, s, strlen(s));
	}
}

static uint32_t read_midr(void) {
	uint32_t val;
	__asm__ volatile("mrc p15, 0, %0, c0, c0, 0" : "=r"(val));
	return val;
}

static uint32_t read_actlr(void) {
	uint32_t val;
	__asm__ volatile("mrc p15, 0, %0, c1, c0, 1" : "=r"(val));
	return val;
}

static uint32_t query_smc(uint32_t cmd, uint32_t a0) {
	register uint32_t r0 __asm__("r0") = a0;
	register uint32_t r1 __asm__("r1") = 0;
	register uint32_t r2 __asm__("r2") = 0;
	register uint32_t r3 __asm__("r3") = 0;
	register uint32_t r12 __asm__("r12") = cmd;

	__asm__ volatile(
		".arch_extension sec\n\t"
		"smc #0\n\t"
		: "+r"(r0), "+r"(r1), "+r"(r2), "+r"(r3)
		: "r"(r12)
		: "cc", "memory"
	);
	return r0;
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

	uint32_t midr  = read_midr();
	uint32_t actlr = read_actlr();
	snprintf(g_line, sizeof(g_line),
	         "MIDR:  0x%08lX (r%lup%lu)\nACTLR: 0x%08lX\n",
	         (unsigned long)midr,
	         (unsigned long)((midr >> 20) & 0xF),
	         (unsigned long)(midr & 0xF),
	         (unsigned long)actlr);
	log_str(fd, g_line);

	uint32_t smc_bus  = query_smc(0x114, 1);
	uint32_t smc_xbar = query_smc(0x114, 3);
	snprintf(g_line, sizeof(g_line),
	         "SMC 0x114: bus_lvl=0x%08lX gpu_xbar_lvl=0x%08lX\n",
	         (unsigned long)smc_bus, (unsigned long)smc_xbar);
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

	SceUID uid = ksceKernelAllocMemBlock("clk_ro",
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

	snprintf(g_out_path, sizeof(g_out_path), "ux0:data/clock_probe/cdump_%s.bin", modname);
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
	         "MODULE %s: modid=0x%08X nid=0x%08lX base=0x%08lX sz=0x%08lX (wrote=0x%08lX)\n",
	         modname, tinfo.modid, (unsigned long)tinfo.module_nid,
	         (unsigned long)(uintptr_t)base, (unsigned long)map_size, (unsigned long)written);
	log_str(info_fd, g_line);
}

void _start() __attribute__((weak, alias("module_start")));

int module_start(SceSize argc, const void *args) {
	(void)argc;
	(void)args;

	ksceIoMkdir("ux0:data", 0777);
	ksceIoMkdir("ux0:data/clock_probe", 0777);

	SceUID fd = ksceIoOpen("ux0:data/clock_probe/clock_info.txt",
	                       SCE_O_WRONLY | SCE_O_CREAT | SCE_O_TRUNC, 0777);
	if (fd < 0)
		return SCE_KERNEL_START_NO_RESIDENT;

	log_str(fd, "LinuxOnVita Read-Only Clock Probe v1.02\n\n");
	dump_power_and_clocks(fd);
	dump_mmio_ro(fd, "Pervasive BaseClk", 0xE3103000UL, 0x1000, 0x0, 0x64);
	dump_mmio_ro(fd, "Pervasive Reset SPI/I2C", 0xE3101000UL, 0x1000, 0x100, 0x40);
	dump_mmio_ro(fd, "Pervasive Gate SPI/I2C",  0xE3102000UL, 0x1000, 0x100, 0x40);
	dump_mmio_ro(fd, "GPIO0",                   0xE20A0000UL, 0x1000, 0x0,   0x40);

	log_str(fd, "\n");
	static const char * const mods[] = {
		"SceMotionDev", "SceUdcd", "SceUsbServ"
	};
	for (unsigned int i = 0; i < sizeof(mods) / sizeof(mods[0]); i++) {
		dump_kernel_module_text(fd, mods[i]);
	}

	ksceIoClose(fd);
	return SCE_KERNEL_START_NO_RESIDENT;
}

int module_stop(SceSize argc, const void *args) {
	(void)argc;
	(void)args;
	return SCE_KERNEL_STOP_SUCCESS;
}
