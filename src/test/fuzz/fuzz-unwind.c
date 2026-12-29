/*
 * fuzz-unwind: the unwinder's reader of .eh_frame (runtime/linux/unwind.c) on
 * arbitrary bytes.  The input is what is in a CIE and in an FDE, after their
 * lengths and identifiers, which are made here:
 *
 *   byte 0: how much of the rest is the CIE's, in 256ths; bytes 1-2: the pc's
 *   distance from the function's start; then the two.
 *
 * Oracle: ASan (the buffer ends where the FDE does) and UBSan, and an end: no
 * loop of an expression goes on for ever.  Memory the tables point to is not
 * read: a load gives a value made of its address.
 */
#define UNWIND_LOAD(address) (*(const uptr *)unwind_load(address))
static const void *unwind_load(unsigned long address);
#include "../../runtime/linux/unwind.c"

void *malloc(unsigned long size);
void free(void *memory);

static const void *unwind_load(unsigned long address)
{
    static unsigned long value;
    value = address * 0x9e3779b97f4a7c15ul;
    return &value;
}

int LLVMFuzzerTestOneInput(const u8 *data, unsigned long size)
{
    static u32 head;
    if (size < 3 || size > 1 << 16)
        return 0;
    const u32 rest = (u32)size - 3;
    const u32 cie_size = (u32)((u64)rest * data[0] / 256);
    const u32 fde_size = rest - cie_size;
    const u32 fde_at = 8 + cie_size;
    u8 *section = malloc(fde_at + 8 + fde_size);

    head = 4 + cie_size;
    __builtin_memcpy(section, &head, 4);
    head = 0;
    __builtin_memcpy(section + 4, &head, 4);
    __builtin_memcpy(section + 8, data + 3, cie_size);
    head = 4 + fde_size;
    __builtin_memcpy(section + fde_at, &head, 4);
    head = fde_at + 4; /* back from here to the CIE */
    __builtin_memcpy(section + fde_at + 4, &head, 4);
    __builtin_memcpy(section + fde_at + 8, data + 3 + cie_size, fde_size);

    uptr registers[NREG];
    for (int i = 0; i < NREG; i++)
        registers[i] = 0x7f0000001000ul + (uptr)i * 0x111;
    Context c;
    FrameInfo info;
    context_make(&c, registers);
    frame_info_start(&info);
    /* (twice: the second time with the CIE and its row kept) */
    for (int i = 0; i < 2; i++)
        if (fde_parse(section + fde_at, &info.fde) &&
            frame_rules(&c, &info, info.fde.start + read16(data + 1)))
            (void)frame_step(&c, &info);
    free(section);
    return 0;
}
