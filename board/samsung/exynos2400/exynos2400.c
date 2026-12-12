// SPDX-License-Identifier: GPL-2.0
/*
 * Samsung Galaxy S24 (Exynos 2400) board
 *
 * Chainloaded by S-Boot as the boot.img kernel. The Linux Image is appended
 * to the U-Boot binary, padded to PAYLOAD_OFFSET, and is booted at EL1.
 */

#include <asm/armv8/mmu.h>
#include <asm/io.h>
#include <asm/sections.h>
#include <asm/system.h>
#include <dm/ofnode.h>
#include <env.h>
#include <errno.h>
#include <fdtdec.h>
#include <init.h>
#include <linux/bitops.h>
#include <linux/sizes.h>
#include <string.h>

DECLARE_GLOBAL_DATA_PTR;

#define SCTLR_A			BIT(1)

#define PAYLOAD_OFFSET		SZ_4M

/*
 * Carveouts start at 0x8b400000 (see the reserved-memory nodes). Relocate
 * below them, in the free window above the loaded Linux payload.
 */
#define RELOC_CEILING		0x8a000000UL

/* S-Boot leaves the cluster watchdogs running; they reset the phone in ~60 s */
#define WDT_CL0_BASE		0x10040000
#define WDT_CL1_BASE		0x10050000
#define WTCON			0x00
#define WTCON_ENABLE		BIT(5)
#define WTCON_RESET_ENABLE	BIT(0)

/* DRAM banks plus the peripheral block and a sentinel, filled in at runtime */
static struct mm_region exynos2400_mem_map[CONFIG_NR_DRAM_BANKS + 2] = {
	{
		/* Peripheral MMIO block: CMUs, DECON, ABOX, G3D, ... */
		.virt = 0x10000000UL,
		.phys = 0x10000000UL,
		.size = 0x20000000UL,
		.attrs = PTE_BLOCK_MEMTYPE(MT_DEVICE_NGNRNE) |
			 PTE_BLOCK_NON_SHARE | PTE_BLOCK_PXN | PTE_BLOCK_UXN,
	},
};

struct mm_region *mem_map = exynos2400_mem_map;

/* In .data on purpose: set before relocation, .bss is cleared afterwards */
static ulong load_addr = 1;

static void exynos2400_parse_dram_banks(const void *fdt)
{
	u64 addr, size = 0;
	int index = 1;
	int offset;
	u32 na, ns, i;

	if (fdt_check_header(fdt) < 0)
		return;

	na = fdt_address_cells(fdt, 0);
	ns = fdt_size_cells(fdt, 0);

	fdt_for_each_subnode(offset, fdt, 0) {
		if (strncmp(fdt_get_name(fdt, offset, NULL), "memory", 6))
			continue;

		for (i = 0; index <= CONFIG_NR_DRAM_BANKS; i++) {
			addr = fdtdec_get_addr_size_fixed(fdt, offset, "reg", i,
							  na, ns, &size, false);
			if (addr == FDT_ADDR_T_NONE)
				break;
			if (!size)
				continue;

			exynos2400_mem_map[index].phys = addr;
			exynos2400_mem_map[index].virt = addr;
			exynos2400_mem_map[index].size = size;
			exynos2400_mem_map[index].attrs =
				PTE_BLOCK_MEMTYPE(MT_NORMAL) |
				PTE_BLOCK_INNER_SHARE;
			index++;
		}
	}
}

/*
 * S-Boot enters at EL2 with the MMU off but SCTLR_EL2.A set. With the MMU off
 * all accesses are Device memory, so any unaligned access (memset, memcpy)
 * would fault.
 */
static void exynos2400_clear_sctlr_a(void)
{
	unsigned long sctlr;

	switch (current_el()) {
	case 2:
		asm volatile("mrs %0, sctlr_el2" : "=r"(sctlr));
		sctlr &= ~SCTLR_A;
		asm volatile("msr sctlr_el2, %0" : : "r"(sctlr));
		break;
	case 1:
		asm volatile("mrs %0, sctlr_el1" : "=r"(sctlr));
		sctlr &= ~SCTLR_A;
		asm volatile("msr sctlr_el1, %0" : : "r"(sctlr));
		break;
	}
	asm volatile("isb");
}

static void exynos2400_wdt_disable(unsigned long base)
{
	clrbits_le32(base + WTCON, WTCON_ENABLE | WTCON_RESET_ENABLE);
}

int board_fdt_blob_setup(void **fdtp)
{
	/* The embedded DT is only a placeholder; use the one from S-Boot */
	*fdtp = (void *)get_prev_bl_fdt_addr();

	return fdt_check_header(*fdtp) ? -EINVAL : 0;
}

int timer_init(void)
{
	ofnode timer;

	/* S-Boot does not program CNTFRQ_EL0; the DT has the real rate */
	timer = ofnode_by_compatible(ofnode_null(), "arm,armv8-timer");
	gd->arch.timer_rate_hz = ofnode_read_u32_default(timer,
							 "clock-frequency", 0);

	return 0;
}

int board_early_init_f(void)
{
	exynos2400_clear_sctlr_a();
	load_addr = (ulong)__image_copy_start;
	exynos2400_parse_dram_banks(gd->fdt_blob);

	return 0;
}

int dram_init(void)
{
	unsigned int i;

	/*
	 * Run from the bank S-Boot loaded us into: the largest bank is a high
	 * one that is not where firmware expects the bootloader to live.
	 */
	for (i = 0; i < CONFIG_NR_DRAM_BANKS; i++) {
		struct mm_region *r = &exynos2400_mem_map[i + 1];

		if (load_addr >= r->phys && load_addr < r->phys + r->size) {
			gd->ram_base = r->phys;
			gd->ram_size = r->size;
			break;
		}
	}

	return gd->ram_size ? 0 : -ENODEV;
}

int dram_init_banksize(void)
{
	unsigned int i;

	for (i = 0; i < CONFIG_NR_DRAM_BANKS; i++) {
		gd->dram[i].start = exynos2400_mem_map[i + 1].phys;
		gd->dram[i].size = exynos2400_mem_map[i + 1].size;
	}

	return 0;
}

phys_size_t board_get_usable_ram_top(phys_size_t total_size)
{
	return RELOC_CEILING;
}

int board_init(void)
{
	return 0;
}

int board_late_init(void)
{
	/*
	 * Nothing feeds the S-Boot watchdogs once Linux runs, and no Linux
	 * driver owns them yet.
	 */
	exynos2400_wdt_disable(WDT_CL0_BASE);
	exynos2400_wdt_disable(WDT_CL1_BASE);

	env_set_hex("kernel_addr_r", load_addr + PAYLOAD_OFFSET);
	env_set_hex("fdt_addr", get_prev_bl_fdt_addr());

	return 0;
}
