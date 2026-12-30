/* tile.cpp: x86-64 assembler, AMX: the tile registers' configuration, loads,
 * stores, dot products and rows.
 *
 * x64_i_tile returns X64_NEXT for a mnemonic that is not AMX's.  The bytes equal
 * LLVM MC's; a bad operand shape fails the assembly. */
module;

#include <array>
#include <stdint.h>
#include <string_view>

module as;

import :internal;
import :x64;

extern "C++" {

namespace as
{

namespace
{
/* the mandatory prefix of a VEX or EVEX form */
enum class TilePrefix : uint8_t { None, P66, PF3, PF2 };
enum class TileForm : uint8_t {
    Memory,  /* configuration, 64 bytes of memory */
    None,    /* no operand */
    Zero,    /* one tile */
    Load,    /* memory with an index, to a tile */
    Store,   /* a tile to such memory */
    Product, /* two tiles added to a third */
    Row      /* the row of a tile that a register or a number names, to a zmm */
};
struct TileInstruction {
    std::string_view name;
    TileForm form;
    TilePrefix prefix;
    uint8_t opcode; /* in the map 0f 38 */
};
} // namespace

static constexpr auto tile_instructions = std::to_array<TileInstruction>({
    {.name = "ldtilecfg",
     .form = TileForm::Memory,
     .prefix = TilePrefix::None,
     .opcode = 0x49},
    {.name = "sttilecfg",
     .form = TileForm::Memory,
     .prefix = TilePrefix::P66,
     .opcode = 0x49},
    {.name = "tilerelease",
     .form = TileForm::None,
     .prefix = TilePrefix::None,
     .opcode = 0x49},
    {.name = "tilezero",
     .form = TileForm::Zero,
     .prefix = TilePrefix::PF2,
     .opcode = 0x49},
    {.name = "tileloadd",
     .form = TileForm::Load,
     .prefix = TilePrefix::PF2,
     .opcode = 0x4b},
    {.name = "tileloaddt1",
     .form = TileForm::Load,
     .prefix = TilePrefix::P66,
     .opcode = 0x4b},
    {.name = "tilestored",
     .form = TileForm::Store,
     .prefix = TilePrefix::PF3,
     .opcode = 0x4b},
    {.name = "tdpbuud",
     .form = TileForm::Product,
     .prefix = TilePrefix::None,
     .opcode = 0x5e},
    {.name = "tdpbusd",
     .form = TileForm::Product,
     .prefix = TilePrefix::P66,
     .opcode = 0x5e},
    {.name = "tdpbsud",
     .form = TileForm::Product,
     .prefix = TilePrefix::PF3,
     .opcode = 0x5e},
    {.name = "tdpbssd",
     .form = TileForm::Product,
     .prefix = TilePrefix::PF2,
     .opcode = 0x5e},
    {.name = "tdpbf16ps",
     .form = TileForm::Product,
     .prefix = TilePrefix::PF3,
     .opcode = 0x5c},
    {.name = "tdpfp16ps",
     .form = TileForm::Product,
     .prefix = TilePrefix::PF2,
     .opcode = 0x5c},
    {.name = "tcmmimfp16ps",
     .form = TileForm::Product,
     .prefix = TilePrefix::P66,
     .opcode = 0x6c},
    {.name = "tcmmrlfp16ps",
     .form = TileForm::Product,
     .prefix = TilePrefix::None,
     .opcode = 0x6c},
    {.name = "tilemovrow",
     .form = TileForm::Row,
     .prefix = TilePrefix::P66,
     .opcode = 0x4a},
});

static bool is_tile(const as::XOp &o)
{
    return o.kind == as::XkReg && o.cls == as::XrTile;
}

static bool is_memory(as::XOp &o)
{
    if (o.kind == as::XkExpr)
        o.kind = as::XkMem;
    return o.kind == as::XkMem && !o.vsib;
}

/* tilemovrow $row or %r32, tmm, zmm: EVEX, 512 bits */
static int tile_row(as::Context *a, as::XForm f, as::XOp *o, int nops)
{
    if (nops != 3 || !is_tile(o[1]) || o[2].kind != as::XkReg ||
        o[2].cls != as::XrZmm || o[2].mask)
        return as::x64_operands_refused(a);
    f.reg = o[2].reg;
    f.rm = &o[1];
    f.tuple = 64;
    f.evex_length = 2;
    if (as::x64_is_general(&o[0], 4)) {
        f.vvvv = o[0].reg;
        return as::x64_emit(a, &f);
    }
    if (o[0].kind != as::XkImm)
        return as::x64_operands_refused(a);
    static constexpr std::array<uint8_t, 3> by_number = {0x0f, 0x3a, 0x07};
    int64_t row = 0;
    f.op = by_number.data();
    f.isz = 1;
    as::x64_imm(a, &o[0], &f, &row);
    f.imm = row;
    return as::x64_emit(a, &f);
}

static int tile_emit(as::Context *a, const TileInstruction &in, as::XOp *o,
                     int nops)
{
    const std::array<uint8_t, 3> bytes = {0x0f, 0x38, in.opcode};
    as::XForm f = {
        .opsz16 = in.prefix == TilePrefix::P66, .op = bytes.data(), .nop = 3};
    f.vex = 1;
    if (in.prefix == TilePrefix::PF3)
        f.rep = 0xf3;
    if (in.prefix == TilePrefix::PF2)
        f.rep = 0xf2;
    as::XOp first_register = {}; /* number 0, in ModRM.rm */

    switch (in.form) {
    case TileForm::Memory:
        if (nops != 1 || !is_memory(o[0]))
            break;
        f.rm = &o[0];
        return as::x64_emit(a, &f);
    case TileForm::None:
        if (nops)
            break;
        f.rm = &first_register;
        return as::x64_emit(a, &f);
    case TileForm::Zero:
        if (nops != 1 || !is_tile(o[0]))
            break;
        f.reg = o[0].reg;
        f.rm = &first_register;
        return as::x64_emit(a, &f);
    case TileForm::Load:
    case TileForm::Store: {
        if (nops != 2)
            break;
        const bool is_load = in.form == TileForm::Load;
        const as::XOp &tile = is_load ? o[1] : o[0];
        as::XOp &memory = is_load ? o[0] : o[1];
        if (!is_tile(tile) || !is_memory(memory) || memory.base == 16)
            break;
        f.reg = tile.reg;
        f.rm = &memory;
        f.needs_sib = 1; /* (the index is the stride, also when it is none) */
        return as::x64_emit(a, &f);
    }
    case TileForm::Product:
        if (nops != 3 || !is_tile(o[0]) || !is_tile(o[1]) || !is_tile(o[2]))
            break;
        /* ([intel]: the three must differ) */
        if (o[0].reg == o[1].reg || o[1].reg == o[2].reg ||
            o[0].reg == o[2].reg)
            return as::error_report(a, "all tmm registers must be distinct");
        f.vvvv = o[0].reg;
        f.rm = &o[1];
        f.reg = o[2].reg;
        return as::x64_emit(a, &f);
    case TileForm::Row:
        return tile_row(a, f, o, nops);
    }
    return as::x64_operands_refused(a);
}

int x64_i_tile(as::Context *a, char *mn, as::XOp *o, int nops)
{
    const std::string_view name = mn;
    if (!name.starts_with('t') && name != "ldtilecfg" && name != "sttilecfg")
        return as::X64Next;
    for (const TileInstruction &in : tile_instructions)
        if (name == in.name)
            return tile_emit(a, in, o, nops);
    return as::X64Next;
}

} // namespace as

} // extern "C++"
