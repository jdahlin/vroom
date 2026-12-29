/* compact-unwind.cpp: Mach-O's compact unwind information for arm64, made from the .cfi_* directives:
 * a 32-byte entry per function in __LD,__compact_unwind, which the linker gathers into
 * __TEXT,__unwind_info.  An entry holds the function's address, its length, its encoding, and the
 * personality routine's and the LSDA's addresses.
 *
 * An encoding describes a function's body, not its prologue and epilogue: how its frame is found and
 * which pairs of callee-saved registers are below it, in one fixed order.  A frame that has no
 * encoding says that DWARF describes it, and is left for eh_frame_emit.
 *
 * The encodings: UNWIND_ARM64_* of
 *   https://github.com/llvm/llvm-project/blob/main/libunwind/include/mach-o/compact_unwind_encoding.h */
module;

#include <array>
#include <stdint.h>
#include <string.h>
#include <string_view>

module as;

import :internal;

extern "C++" {

namespace as
{

static constexpr uint32_t CompactFrameless =
    0x02000000; /* | the frame's size / 16 << 12 */
static constexpr uint32_t CompactDwarf = 0x03000000;
static constexpr uint32_t CompactFrame = 0x04000000;
static constexpr uint32_t CompactHasLsda = 0x40000000;
static constexpr uint32_t CompactPairX19 =
    0x001; /* x19 and x20; each pair's bit is twice the last */
static constexpr uint32_t CompactPairD8 = 0x100;

static constexpr uint32_t DwarfFramePointer = 29;
static constexpr uint32_t DwarfLinkRegister = 30;
static constexpr uint32_t DwarfSp = 31;
static constexpr uint32_t DwarfD8 = 72;

namespace
{

/* what a frame's directives say once all have run */
struct FrameState {
    uint32_t cfa_register = DwarfSp;
    int64_t cfa_offset = 0;
    std::array<int64_t, 96> saved = {}; /* offsets from the CFA; 0: not saved */
    uint32_t saved_count = 0;
};

} // namespace

/* false: a directive that only DWARF can express */
static bool frame_state_find(const as::Context *a,
                             const as::FrameDescription &f, FrameState *state)
{
    for (uint32_t k = 0; k < f.instruction_count; k++) {
        const as::CfiInstruction &c =
            a->cfi_instructions[f.first_instruction + k];
        switch (c.operation) {
        case as::AsCfiDefCfa:
            state->cfa_register = c.register_first;
            state->cfa_offset = c.offset;
            break;
        case as::AsCfiDefCfaOffset:
            state->cfa_offset = c.offset;
            break;
        case as::AsCfiAdjust:
            state->cfa_offset += c.offset;
            break;
        case as::AsCfiDefCfaRegister:
            state->cfa_register = c.register_first;
            break;
        case as::AsCfiOffset: {
            if (c.register_first >= state->saved.size() || !c.offset)
                return false;
            int64_t &saved = state->saved[c.register_first];
            if (!saved)
                state->saved_count++;
            saved = c.offset;
            break;
        }
        default:
            return false;
        }
    }
    return true;
}

static uint32_t compact_encoding(const as::Context *a,
                                 const as::FrameDescription &f)
{
    FrameState state;
    if (f.is_simple || f.is_signal || f.uses_b_key ||
        !frame_state_find(a, f, &state))
        return CompactDwarf;
    uint32_t encoding = 0;
    int64_t next = 0; /* where the next pair is */
    uint32_t described = 0;
    if (state.cfa_register == DwarfFramePointer) {
        if (state.cfa_offset != 16 || state.saved[DwarfLinkRegister] != -8 ||
            state.saved[DwarfFramePointer] != -16)
            return CompactDwarf;
        encoding = CompactFrame;
        next = -24;
        described = 2;
    } else if (state.cfa_register == DwarfSp) {
        if (state.cfa_offset < 0 || state.cfa_offset % 16 ||
            state.cfa_offset / 16 > 0xfff)
            return CompactDwarf;
        encoding = CompactFrameless |
                   static_cast<uint32_t>(state.cfa_offset / 16) << 12;
        next = -8;
    } else {
        return CompactDwarf;
    }
    for (uint32_t pair = 0; pair < 9; pair++) {
        uint32_t first = 19 + 2 * pair;
        uint32_t bit = CompactPairX19 << pair;
        if (pair >= 5) {
            first = DwarfD8 + 2 * (pair - 5);
            bit = CompactPairD8 << (pair - 5);
        }
        if (!state.saved[first] && !state.saved[first + 1])
            continue;
        if (state.saved[first] != next || state.saved[first + 1] != next - 8)
            return CompactDwarf;
        next -= 16;
        described += 2;
        encoding |= bit;
    }
    if (described != state.saved_count)
        return CompactDwarf;
    return encoding;
}

/* the entries of every frame; those DWARF describes are left in
   frame_descriptions */
void compact_unwind_emit(as::Context *a)
{
    if (a->in_frame_description) {
        as::error_report(a, "unfinished frame");
        return;
    }
    constexpr std::string_view name = "__LD,__compact_unwind,regular,debug";
    constexpr uint32_t entry_size = 32;
    obj::ElfObj *o = a->object;
    uint32_t section = obj::elf_section(
        o, name.data(), static_cast<uint32_t>(name.size()),
        static_cast<uint32_t>(obj::ShtProgbits), obj::ShfAlloc, 0, 0);
    obj::elf_sec(o, section)->align = 3;
    obj::elf_data(o, section);
    uint32_t count = a->frame_descriptions.size();
    uint32_t left = 0;
    for (uint32_t i = 0; i < count; i++) {
        const as::FrameDescription f = a->frame_descriptions[i];
        uint32_t encoding = compact_encoding(a, f);
        uint64_t at = obj::elf_frag(o, section)->size;
        uint8_t *entry = obj::elf_grow(o, section, entry_size);
        memset(entry, 0, entry_size);
        obj::elf_fixup(o, section, at, entry, RAarch64Abs64,
                       {.add = f.start, .sub = 0, .c = 0});
        obj::elf_fixup(o, section, at + 8, entry + 8, RAarch64Abs32,
                       {.add = f.end, .sub = f.start, .c = 0});
        if (encoding != CompactDwarf && f.has_lsda)
            encoding |= CompactHasLsda;
        memcpy(entry + 12, &encoding, 4);
        if (encoding == CompactDwarf) {
            a->frame_descriptions[left++] = f;
            continue;
        }
        if (f.has_personality)
            obj::elf_fixup(o, section, at + 16, entry + 16, RAarch64Abs64,
                           f.personality);
        if (f.has_lsda)
            obj::elf_fixup(o, section, at + 24, entry + 24, RAarch64Abs64,
                           f.lsda);
    }
    while (a->frame_descriptions.size() > left)
        a->frame_descriptions.pop_back();
}

} // namespace as

} // extern "C++"
