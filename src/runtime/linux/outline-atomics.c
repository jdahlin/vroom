/*
 * Which way outline-atomics-aarch64.S goes: whether the processor has the atomic
 * instructions of Armv8.1-A, by the kernel's word for it (Linux's
 * Documentation/arch/arm64/elf_hwcaps.rst).  What runs before this takes the loops,
 * which work beside the instructions.
 */
unsigned long getauxval(unsigned long type);

enum { AT_HWCAP_ = 16, HWCAP_ATOMICS_ = 1 << 8 };

__attribute__((visibility("hidden"))) unsigned char __aarch64_have_lse_atomics;

__attribute__((constructor(100))) static void find_lse_atomics(void)
{
    __aarch64_have_lse_atomics = (getauxval(AT_HWCAP_) & HWCAP_ATOMICS_) != 0;
}
