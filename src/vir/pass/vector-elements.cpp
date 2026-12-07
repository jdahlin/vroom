/*
 * vector-elements (doc/PLAN-vir-passes.md P7, the port of codegen/vir/vector-from-elements.cpp):
 * a vector read from a slot that stores of its elements have just filled, in the same block
 * (_mm_set1_epi16 and the other set intrinsics: a vector initializer), is built from the values
 * instead: vsplat when its 32-bit words are one value, else vsplat and vinsert.  A 256- or
 * 512-bit one (x86-64) is built when every element is one value, or a 256-bit one from 32- and
 * 64-bit stores by vsplat and pblendd.  The element stores are then of a slot nothing reads,
 * which promote-again removes.
 *
 * A block with a vector load of a slot whose every byte it stored is rebuilt on the editing layer
 * (vir/edit.h), the built values put before their loads.  The x86-64 operator codes are the compiler's (vir::SimplifyHost); without
 * a host (virtest) the wide forms that need one are left.
 */
#include <array>
#include "../vir-internal.h"
#include "vir/alias.h"
#include "vir/edit.h"
#include "vir/pass.h"

namespace vir::vector_elements
{

namespace
{

/* arch/x64/codegen/x64-internal.h's X64X86Immediate: the x86 operation takes an immediate,
   in bits 16-23 of its code */
constexpr uint32_t X86_IMMEDIATE = 1u << 13;

struct Elements {
    uint32_t slot;                  /* + 1; 0: none */
    std::array<uint32_t, 64> value; /* at each byte where a store begins */
    std::array<uint8_t, 64> width;  /* ... its bytes; 0: none begins here */
    uint64_t covered;               /* a bit per byte stored */
};

/* where new instructions go: before instruction `at` of the open block */
struct Builder {
    vir::Function *f;
    vir::Editor *ed;
    const vir::SimplifyHost *host;
    uint32_t at;

    uint32_t insn(vir::Op op, vir::Type ty, uint32_t a, uint32_t b,
                  uint32_t c) const
    {
        uint16_t flags = 0;

        if (op == vir::Op::Ext) /* (from 32 bits, zero-extended) */
            flags = 2;
        return ed->insert(
            vir::Insn{
                .op = op, .type = ty, .flags = flags, .a = a, .b = b, .c = c},
            at);
    }

    /* (an i32's high word is 0, rule S2: a negative value's sign bits stay out of it) */
    uint32_t constant(vir::Type ty, int64_t value) const
    {
        auto bits = static_cast<uint64_t>(value);
        uint32_t high = 0;

        if (ty == vir::Type::I64)
            high = static_cast<uint32_t>(bits >> 32);
        return insn(vir::Op::Iconst, ty, 0, static_cast<uint32_t>(bits), high);
    }

    vir::Type type(uint32_t v) const
    {
        return f->insns[v].type;
    }
};

/* a slot a memset has zeroed: the 8-byte half no store has touched holds 0 */
void zero_half(const Builder &W, Elements *E)
{
    for (uint32_t at = 0; at < 16; at += 8)
        if (!(E->covered & 0xffu << at)) {
            E->value[at] = W.constant(vir::Type::I64, 0);
            E->width[at] = 8;
            E->covered |= 0xffu << at;
        }
}

/* the 32-bit word at byte `at` is made of the same values as the one at 0 */
bool word_repeats(const Elements *E, uint32_t at)
{
    for (uint32_t i = 0; i < 4; i++)
        if (E->width[at + i] != E->width[i] ||
            (E->width[i] && E->value[at + i] != E->value[i]))
            return false;
    return true;
}

/* one value stored at every element */
bool one_value(const Elements *E, uint32_t width)
{
    for (uint32_t i = 0; i < 16; i += width)
        if (E->width[i] != width || E->value[i] != E->value[0])
            return false;
    return true;
}

/* v as an i32: a float's bits, a wider integer's low half */
uint32_t as_i32(const Builder &W, uint32_t v)
{
    vir::Type type = W.type(v);

    if (type == vir::Type::I32)
        return v;
    if (type == vir::Type::F32)
        return W.insn(vir::Op::Bitcast, vir::Type::I32, v, 0, 0);
    return W.insn(vir::Op::Trunc, vir::Type::I32, v, 0, 0);
}

/* the 32-bit word at byte `at`, made of its 1-, 2- or 4-byte stores */
uint32_t word_at(const Builder &W, const Elements *E, uint32_t at)
{
    uint32_t width = E->width[at];

    if (width == 4)
        return as_i32(W, E->value[at]);
    uint32_t word = 0;
    uint32_t mask = 0xffff;

    if (width == 1)
        mask = 0xff;
    for (uint32_t i = 0; i < 4; i += width) {
        uint32_t part =
            W.insn(vir::Op::And, vir::Type::I32, as_i32(W, E->value[at + i]),
                   W.constant(vir::Type::I32, mask), 0);

        if (i)
            part = W.insn(vir::Op::Shl, vir::Type::I32, part,
                          W.constant(vir::Type::I32, 8 * i), 0);
        if (word)
            part = W.insn(vir::Op::Or, vir::Type::I32, word, part, 0);
        word = part;
    }
    return word;
}

/* whether two values are the same one: the same instruction, or a pure conversion or constant
   made twice from the same operands */
bool same(const vir::Function *f, uint32_t x, uint32_t y)
{
    if (x == y)
        return true;
    const vir::Insn &p = f->insns[x], &q = f->insns[y];

    if (p.op != q.op || p.type != q.type || p.flags != q.flags || p.a != q.a ||
        p.b != q.b || p.c != q.c)
        return false;
    return p.op == vir::Op::Bitcast || p.op == vir::Op::Ext ||
           p.op == vir::Op::Trunc || p.op == vir::Op::Iconst ||
           p.op == vir::Op::Fconst;
}

/* the x86-64 operation `name`'s code, 0 without a host */
uint32_t x86_code(const Builder &W, const char *name)
{
    if (!W.host || !W.host->x86_operator_code)
        return 0;
    return W.host->x86_operator_code(name);
}

/* a 256-bit vector of 32- and 64-bit stores of different values: each 64 bits to every lane,
 * then blended into its own; 0 when the stores are not those.  (Built in registers: a load of
 * the slot could not be forwarded from the narrower stores.) */
uint32_t blend(const Builder &W, const Elements *E, vir::Type ty)
{
    std::array<uint32_t, 4> word;
    uint32_t built = 0, pblendd = x86_code(W, "pblendd");

    if (vir::type_size(ty) != 32 || E->covered != 0xffffffffu || !pblendd)
        return 0;
    for (uint32_t q = 0; q < 4; q++) {
        uint32_t at = 8 * q, width = E->width[at];

        if (width == 8) {
            if (W.type(E->value[at]) != vir::Type::I64)
                return 0;
        } else if (width != 4 || E->width[at + 4] != 4) {
            return 0;
        } else {
            /* (what as_i32 takes) */
            for (uint32_t i = 0; i < 2; i++) {
                vir::Type type = W.type(E->value[at + 4 * i]);

                if (type != vir::Type::I32 && type != vir::Type::I64 &&
                    type != vir::Type::F32)
                    return 0;
            }
        }
    }
    for (uint32_t q = 0; q < 4; q++) {
        uint32_t at = 8 * q;

        word[q] = E->value[at];
        if (E->width[at] == 8)
            continue;
        bool reused = false;

        for (uint32_t before = 0; before < q && !reused; before++)
            if (E->width[8 * before] == 4 &&
                same(W.f, E->value[8 * before], E->value[at]) &&
                same(W.f, E->value[8 * before + 4], E->value[at + 4])) {
                word[q] = word[before]; /* (the same two values) */
                reused = true;
            }
        if (reused)
            continue;
        std::array<uint32_t, 2> half;

        for (uint32_t i = 0; i < 2; i++)
            half[i] = W.insn(vir::Op::Ext, vir::Type::I64,
                             as_i32(W, E->value[at + 4 * i]), 0, 0);
        half[1] = W.insn(vir::Op::Shl, vir::Type::I64, half[1],
                         W.constant(vir::Type::I64, 32), 0);
        word[q] = W.insn(vir::Op::Or, vir::Type::I64, half[0], half[1], 0);
    }
    for (uint32_t q = 0; q < 4; q++) {
        if (q && word[q] == word[0])
            continue; /* (the same word: already in every lane) */
        uint32_t every = W.insn(vir::Op::Vsplat, ty, word[q], 0, 0);

        if (q)
            every = W.insn(vir::Op::X86, ty, built, every,
                           pblendd | X86_IMMEDIATE | (3u << (2 * q)) << 16);
        built = every;
    }
    return built;
}

/* the 256- or 512-bit vector of one value in every element: that value repeated to 64 bits,
 * then to every lane; 0 when E's stores are not that */
uint32_t wide(const Builder &W, const Elements *E, vir::Type ty)
{
    uint32_t width = E->width[0], bytes = vir::type_size(ty);
    uint64_t all = 0xffffffffu;

    if (bytes == 64)
        all = ~0ull;
    if (E->covered != all ||
        (width != 1 && width != 2 && width != 4 && width != 8))
        return 0;
    for (uint32_t i = 0; i < bytes; i += width)
        if (E->width[i] != width || !same(W.f, E->value[i], E->value[0]))
            return 0;
    vir::Type type = W.type(E->value[0]);
    uint32_t word = E->value[0];
    int64_t constant;

    if (type == vir::Type::F32 && width == 4) {
        /* a float in every lane: its bits */
        if (W.f->insns[word].op == vir::Op::Fconst) {
            word = W.constant(
                vir::Type::I32,
                static_cast<int64_t>(static_cast<int32_t>(W.f->insns[word].b)));
        } else {
            /* (a float not known here is broadcast: nothing is inserted without the host's
               code for that) */
            if (!x86_code(W, "pbroadcastd"))
                return 0;
            word = as_i32(W, word);
        }
        type = vir::Type::I32;
    }
    if (type != vir::Type::I32 && type != vir::Type::I64)
        return 0;
    /* a value of 1, 2 or 4 bytes not known here: broadcast it as it is */
    if (width < 8 && !vir::alias::integer_constant(W.f, word, &constant)) {
        const char *broadcast = "pbroadcastd";

        if (width == 2)
            broadcast = "pbroadcastw";
        else if (width == 1)
            broadcast = "pbroadcastb";
        uint32_t code = x86_code(W, broadcast);

        if (!code)
            return 0;
        uint32_t narrow = as_i32(W, word);

        return W.insn(vir::Op::X86, ty, narrow, narrow, code);
    }
    if (width < 8) {
        uint64_t mask = (1ull << 8 * width) - 1, pattern = 1;

        for (uint32_t i = width; i < 8; i += width)
            pattern |= 1ull << 8 * i;
        if (type == vir::Type::I32)
            word = W.insn(vir::Op::Ext, vir::Type::I64, word, 0, 0);
        word =
            W.insn(vir::Op::And, vir::Type::I64, word,
                   W.constant(vir::Type::I64, static_cast<int64_t>(mask)), 0);
        word = W.insn(vir::Op::Mul, vir::Type::I64, word,
                      W.constant(vir::Type::I64, static_cast<int64_t>(pattern)),
                      0);
    } else if (type != vir::Type::I64) {
        return 0;
    }
    return W.insn(vir::Op::Vsplat, ty, word, 0, 0);
}

/* the vector of type ty that E's stores make; 0 when they do not make one */
uint32_t vector_of(const Builder &W, const Elements *E, vir::Type ty)
{
    uint32_t built = 0;
    vir::Type made = vir::Type::Void;

    if (vir::type_size(ty) > 16) {
        uint32_t one = wide(W, E, ty);

        if (one)
            return one;
        return blend(W, E, ty);
    }
    if (E->covered != 0xffff)
        return 0;
    if (E->width[0] == 8) {
        if (E->width[8] != 8 || W.type(E->value[0]) != vir::Type::I64 ||
            W.type(E->value[8]) != vir::Type::I64)
            return 0;
        made = vir::Type::I64x2;
        built = W.insn(vir::Op::Vsplat, made, E->value[0], 0, 0);
        if (E->value[8] != E->value[0])
            built = W.insn(vir::Op::Vinsert, made, built, E->value[8], 1);
    } else if (one_value(E, 4) && W.type(E->value[0]) == vir::Type::F32) {
        made = vir::Type::F32x4;
        built = W.insn(vir::Op::Vsplat, made, E->value[0], 0, 0);
    } else if (one_value(E, 2)) {
        made = vir::Type::I16x8;
        built = W.insn(vir::Op::Vsplat, made, as_i32(W, E->value[0]), 0, 0);
    } else {
        /* four words, each wholly of stores of one width */
        for (uint32_t at = 0; at < 16; at += 4) {
            uint32_t width = E->width[at];

            if (width != 1 && width != 2 && width != 4)
                return 0;
            for (uint32_t i = 0; i < 4; i += width) {
                if (E->width[at + i] != width)
                    return 0;
                vir::Type vt = W.type(E->value[at + i]);

                if (vt != vir::Type::I32 && vt != vir::Type::I64)
                    return 0;
            }
        }
        made = vir::Type::I32x4;
        built = W.insn(vir::Op::Vsplat, made, word_at(W, E, 0), 0, 0);
        bool one =
            word_repeats(E, 4) && word_repeats(E, 8) && word_repeats(E, 12);

        for (uint32_t lane = 1; lane < 4 && !one; lane++)
            built = W.insn(vir::Op::Vinsert, made, built,
                           word_at(W, E, 4 * lane), lane);
    }
    if (made != ty)
        built = W.insn(vir::Op::Bitcast, ty, built, 0, 0);
    return built;
}

/* the slot address v names, + 1, and its offset; 0 if it names none */
uint32_t slot_of(const vir::Function *f, uint32_t v, uint64_t *offset)
{
    uint32_t slot;
    int64_t off;

    /* (a negative offset is outside the slot: unknown, as an address of no slot) */
    if (!vir::alias::slot_address(f, v, &slot, &off) || off < 0)
        return 0;
    *offset = static_cast<uint64_t>(off);
    return slot + 1;
}

/* every byte of a vector of `bytes` bytes stored, or (a memset's zeros) of its 16 */
bool covered_all(const Elements *E, uint32_t bytes, bool zeroed)
{
    uint64_t all = ~0ull;

    if (bytes < 64)
        all = (1ull << bytes) - 1;
    if (zeroed && bytes == 16)
        return (E->covered & 0xffff) && !(E->covered >> 16);
    return E->covered == all;
}

/*
 * The scan of block b: the element stores of one slot followed, and each vector load of it at
 * offset 0 built from them, the built value put before the load.  ed null: nothing is built;
 * the loads whose bytes are all known are counted (the blocks worth rebuilding).  Else b is
 * rebuilt, and the loads replaced are counted.
 */
uint32_t block_scan(vir::Function *f, vir::Editor *ed,
                    const vir::SimplifyHost *host, uint32_t b)
{
    const vir::Block k = f->blocks[b];
    Elements E = {};
    uint32_t zeroed = 0; /* slot + 1 of the last 16-byte memset of 0 */
    uint32_t replaced = 0;

    if (ed)
        ed->block_restart(b);
    for (uint32_t q = k.first; q < k.first + k.insn_count; q++) {
        const vir::Insn in = f->insns[q];
        uint64_t offset = 0;

        if (in.op == vir::Op::Store && !(in.flags & vir::VirInsnFlagVol)) {
            uint32_t slot = slot_of(f, in.a, &offset);
            uint32_t size = vir::alias::access_bytes(f, &in);

            if (!slot || size > 8 || offset + size > 64) {
                /* a vector store, or one that may write any slot */
                E.slot = 0;
                zeroed = 0;
            } else {
                uint64_t bytes = (1u << size) - 1;

                if (zeroed && zeroed != slot)
                    zeroed = 0;
                /* a byte stored twice: what the slot holds is no longer tracked, its zeros
                   neither */
                if (E.slot == slot && (E.covered & bytes << offset))
                    zeroed = 0;
                if (E.slot != slot || (E.covered & bytes << offset)) {
                    E = {};
                    E.slot = slot;
                }
                E.covered |= bytes << offset;
                E.value[offset] = in.b;
                E.width[offset] = static_cast<uint8_t>(size);
            }
        } else if (in.op == vir::Op::Load && vir::type_is_vector(in.type)) {
            /* (a pinned slot is memory as the source wrote it, SPEC 6.4a: its loads stay) */
            if (E.slot && slot_of(f, in.a, &offset) == E.slot && !offset &&
                !(in.flags & vir::VirInsnFlagVol) &&
                !(f->slot[E.slot - 1].flags & vir::VirSlotFlagPinned)) {
                if (!ed) {
                    replaced += covered_all(&E, vir::type_size(in.type),
                                            zeroed == E.slot);
                    continue;
                }
                Builder W{.f = f, .ed = ed, .host = host, .at = q};

                if (zeroed == E.slot)
                    zero_half(W, &E);
                uint32_t value = vector_of(W, &E, in.type);

                if (value) {
                    replaced++;
                    ed->replace(q, value);
                    continue;
                }
            }
        } else if (vir::opcode_info(in.op).effects &
                   (vir::VirEffectW | vir::VirEffectC | vir::VirEffectA |
                    vir::VirEffectF)) {
            /* a memset before the stores begins again; anything else may write */
            int64_t value = 0, bytes = 0;

            E.slot = 0;
            zeroed = 0;
            if (in.op == vir::Op::Memset &&
                vir::alias::integer_constant(f, in.b, &value) && !value &&
                vir::alias::integer_constant(f, in.c, &bytes) && bytes >= 16) {
                uint32_t slot = slot_of(f, in.a, &offset);

                if (!offset)
                    zeroed = slot;
            }
        }
        if (ed)
            ed->copy(q);
    }
    return replaced;
}

} // namespace

} // namespace vir::vector_elements

namespace vir
{

bool vector_elements_run(vir::Function *f, vir::PassContext *ctx)
{
    using namespace vir::vector_elements;
    const vir::SimplifyHost *host = ctx->simplify_host;
    uint32_t nb = f->block_count;
    bool any = false;

    if (!f->slot_count)
        return false;
    /* f->scratch: whether block b is worth rebuilding */
    for (uint32_t b = 0; b < nb; b++) {
        f->scratch[b] = block_scan(f, nullptr, host, b);
        any = any || f->scratch[b];
    }
    if (!any)
        return false;
    vir::Editor ed(f);
    uint32_t replaced = 0;

    /* (a candidate where nothing is built is copied as it was) */
    for (uint32_t b = 0; b < nb; b++)
        if (f->scratch[b])
            replaced += block_scan(f, &ed, host, b);
    ctx->changes += replaced;
    if (!ed.finish())
        return true;
    return replaced != 0;
}

} // namespace vir
