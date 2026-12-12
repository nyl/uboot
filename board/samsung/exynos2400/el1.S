/* SPDX-License-Identifier: GPL-2.0+ */
/*
 * EL2 to EL1 hand-off for the Galaxy S24.
 *
 * The generic armv8_switch_to_el1_m leaves CPTR_EL2.TZ/TSM set, never
 * initialises MDCR_EL2 or ICC_SRE_EL2 and ignores QARMA3 pointer
 * authentication, so Linux at EL1 traps to EL2 on this SoC. Do the drop here
 * instead, with the Exynos 2400 (SVE, SME, PMUv3, GICv3, PAuth) known to be
 * present, so the generic macro stays untouched for every other board.
 *
 * bootm calls this hook after cleanup_before_linux(), with the caches and MMU
 * off, and before armv8_switch_to_el1(). Once we return at EL1 that function
 * sees it is already at EL1 and jumps straight to the kernel.
 */

#include <linux/linkage.h>
#include <asm/system.h>

#define IH_ARCH_ARM64_NR	22

/* void update_os_arch_secondary_cores(uint8_t os_arch) */
ENTRY(update_os_arch_secondary_cores)
	mrs	x1, CurrentEL
	cmp	x1, #8				/* EL2? */
	b.ne	1f
	cmp	w0, #IH_ARCH_ARM64_NR		/* only AArch64 kernels */
	b.ne	1f

	/* Enable EL1 access to the timers */
	mrs	x1, cnthctl_el2
	orr	x1, x1, #(CNTHCTL_EL2_EL1PCEN_EN | CNTHCTL_EL2_EL1PCTEN_EN)
	msr	cnthctl_el2, x1
	msr	cntvoff_el2, xzr

	mrs	x1, midr_el1
	msr	vpidr_el2, x1
	mrs	x1, mpidr_el1
	msr	vmpidr_el2, x1

	/* No coprocessor traps: RES1 bits only, TZ (8) and TSM (12) clear */
	mov	x1, #(CPTR_EL2_RES1 & ~((1 << 8) | (1 << 12)))
	msr	cptr_el2, x1
	msr	hstr_el2, xzr
	mov	x1, #CPACR_EL1_FPEN_EN
	msr	cpacr_el1, x1

	/* EL1 owns the whole PMU */
	mrs	x1, pmcr_el0
	ubfx	x1, x1, #11, #5
	msr	mdcr_el2, x1

	/* EL1 uses the GICv3 system registers */
	mrs	x1, icc_sre_el2
	orr	x1, x1, #0x1			/* SRE */
	orr	x1, x1, #0x8			/* Enable */
	msr	icc_sre_el2, x1
	isb

	ldr	x1, =(SCTLR_EL1_RES1 | SCTLR_EL1_UCI_DIS | \
		      SCTLR_EL1_EE_LE | SCTLR_EL1_WXN_DIS | \
		      SCTLR_EL1_NTWE_DIS | SCTLR_EL1_NTWI_DIS | \
		      SCTLR_EL1_UCT_DIS | SCTLR_EL1_DZE_DIS | \
		      SCTLR_EL1_ICACHE_DIS | SCTLR_EL1_UMA_DIS | \
		      SCTLR_EL1_SED_EN | SCTLR_EL1_ITD_EN | \
		      SCTLR_EL1_CP15BEN_DIS | SCTLR_EL1_SA0_DIS | \
		      SCTLR_EL1_SA_DIS | SCTLR_EL1_DCACHE_DIS | \
		      SCTLR_EL1_ALIGN_DIS | SCTLR_EL1_MMU_DIS)
	msr	sctlr_el1, x1

	mov	x1, sp
	msr	sp_el1, x1
	mrs	x1, vbar_el2
	msr	vbar_el1, x1

	/* AArch64 EL1, no hypercalls, PAuth not trapped */
	ldr	x1, =(HCR_EL2_RW_AARCH64 | HCR_EL2_HCD_DIS | \
		      HCR_EL2_APK | HCR_EL2_API)
	msr	hcr_el2, x1

	ldr	x1, =(SPSR_EL_DEBUG_MASK | SPSR_EL_SERR_MASK | \
		      SPSR_EL_IRQ_MASK | SPSR_EL_FIQ_MASK | \
		      SPSR_EL_M_AARCH64 | SPSR_EL_M_EL1H)
	msr	spsr_el2, x1
	msr	elr_el2, x30
	eret
1:	ret
ENDPROC(update_os_arch_secondary_cores)
