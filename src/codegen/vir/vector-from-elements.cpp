/*
 * A vector read from a slot that stores of its elements have just filled (_mm_set1_epi16 and
 * the other set intrinsics: a vector initializer) is built from the values instead: vsplat when
 * its 32-bit words are one value, else vsplat and vinsert.  A 256-bit one (AVX2) is built when
 * every element is one value.  The element stores are then of a slot nothing reads.
 */
#include "common/literal.h"
#include "../walk/walk.h"
#include "../walk/proto.h"
#include "preir.h"
#include "../../arch/x64/codegen/x64-internal.h"
#include "simplify.h"

struct virbuild_elements {
    uint32_t slot;      /* + 1; 0: none */
    uint32_t value[64]; /* at each byte where a store begins */
    uint8_t width[64];  /* ... its bytes; 0: none begins here */
    uint64_t covered;   /* a bit per byte stored */
};

/* a slot a memset has zeroed: the 8-byte half no store has touched holds 0 */
static void virbuild_elements_zero_half(codegen_context *e,
                                        virbuild_elements *E)
{
    for (uint32_t at = 0; at < 16; at += 8)
        if (!(E->covered & 0xffu << at)) {
            E->value[at] = virbuild_constant_integer(e, vir::VIR_TYPE_I64, 0);
            E->width[at] = 8;
            E->covered |= 0xffu << at;
        }
}

/* the 32-bit word at byte `at` is made of the same values as the one at 0 */
static bool virbuild_elements_word_repeats(const virbuild_elements *E,
                                           uint32_t at)
{
    for (uint32_t i = 0; i < 4; i++)
        if (E->width[at + i] != E->width[i] ||
            (E->width[i] && E->value[at + i] != E->value[i]))
            return false;
    return true;
}

/* one value stored at every element */
static bool virbuild_elements_one_value(const virbuild_elements *E,
                                        uint32_t width)
{
    for (uint32_t i = 0; i < 16; i += width)
        if (E->width[i] != width || E->value[i] != E->value[0])
            return false;
    return true;
}

struct virbuild_elements_at {
    codegen_context *context;
    uint32_t block;
    uint32_t *prev; /* new instructions go after it */
};

static uint32_t virbuild_elements_insn(const virbuild_elements_at *W,
                                       uint32_t op, uint32_t ty, uint32_t a,
                                       uint32_t b, uint32_t c)
{
    uint16_t flags = 0;

    if (op == vir::VIR_OP_EXT) /* (from 32 bits, zero-extended) */
        flags = 2;
    vir::Insn in =
        VCC_LITERAL(vir::Insn, (uint8_t)op, (uint8_t)ty, flags, a, b, c);

    return virbuild_preir_insn_insert(W->context, W->block, W->prev, in);
}

/* v as an i32: a float's bits, a wider integer's low half */
static uint32_t virbuild_elements_i32(const virbuild_elements_at *W, uint32_t v)
{
    uint32_t type = W->context->vir_builder->insns[v].insn.type;
    if (type == vir::VIR_TYPE_I32)
        return v;
    if (type == vir::VIR_TYPE_F32)
        return virbuild_elements_insn(W, vir::VIR_OP_BITCAST, vir::VIR_TYPE_I32,
                                      v, 0, 0);
    return virbuild_elements_insn(W, vir::VIR_OP_TRUNC, vir::VIR_TYPE_I32, v, 0,
                                  0);
}

/* the 32-bit word at byte `at`, made of its 1-, 2- or 4-byte stores */
static uint32_t virbuild_elements_word(const virbuild_elements_at *W,
                                       const virbuild_elements *E, uint32_t at)
{
    codegen_context *e = W->context;
    uint32_t width = E->width[at];

    if (width == 4)
        return virbuild_elements_i32(W, E->value[at]);
    uint32_t word = 0;
    uint32_t mask = 0xffff;

    if (width == 1)
        mask = 0xff;
    for (uint32_t i = 0; i < 4; i += width) {
        uint32_t part = virbuild_elements_insn(
            W, vir::VIR_OP_AND, vir::VIR_TYPE_I32,
            virbuild_elements_i32(W, E->value[at + i]),
            virbuild_constant_integer(e, vir::VIR_TYPE_I32, mask), 0);

        if (i)
            part = virbuild_elements_insn(
                W, vir::VIR_OP_SHL, vir::VIR_TYPE_I32, part,
                virbuild_constant_integer(e, vir::VIR_TYPE_I32, 8 * i), 0);
        if (word)
            part = virbuild_elements_insn(W, vir::VIR_OP_OR, vir::VIR_TYPE_I32,
                                          word, part, 0);
        word = part;
    }
    return word;
}

/* a 256-bit vector of 32- and 64-bit stores of different values: each 64 bits
 * to every lane, then blended into its own; 0 when the stores are not those.
 * (Built in registers: a load of the slot could not be forwarded from the
 * narrower stores.) */
static bool virbuild_elements_same(virbuild_context *V, uint32_t x, uint32_t y);

static uint32_t virbuild_elements_blend(const virbuild_elements_at *W,
                                        const virbuild_elements *E, uint32_t ty)
{
    codegen_context *e = W->context;
    virbuild_context *V = e->vir_builder;
    uint32_t word[4], built = 0;

    if (vir::type_size(ty) != 32 || E->covered != 0xffffffffu)
        return 0;
    for (uint32_t q = 0; q < 4; q++) {
        uint32_t at = 8 * q, width = E->width[at];

        if (width == 8) {
            if (V->insns[E->value[at]].insn.type != vir::VIR_TYPE_I64)
                return 0;
        } else if (width != 4 || E->width[at + 4] != 4) {
            return 0;
        } else {
            /* (what virbuild_elements_i32 takes) */
            for (uint32_t i = 0; i < 2; i++) {
                uint32_t type = V->insns[E->value[at + 4 * i]].insn.type;
                if (type != vir::VIR_TYPE_I32 && type != vir::VIR_TYPE_I64 &&
                    type != vir::VIR_TYPE_F32)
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
                virbuild_elements_same(V, E->value[8 * before], E->value[at]) &&
                virbuild_elements_same(V, E->value[8 * before + 4],
                                       E->value[at + 4])) {
                word[q] = word[before]; /* (the same two values) */
                reused = true;
            }
        if (reused)
            continue;
        uint32_t half[2];

        for (uint32_t i = 0; i < 2; i++)
            half[i] = virbuild_elements_insn(
                W, vir::VIR_OP_EXT, vir::VIR_TYPE_I64,
                virbuild_elements_i32(W, E->value[at + 4 * i]), 0, 0);
        half[1] = virbuild_elements_insn(
            W, vir::VIR_OP_SHL, vir::VIR_TYPE_I64, half[1],
            virbuild_constant_integer(e, vir::VIR_TYPE_I64, 32), 0);
        word[q] = virbuild_elements_insn(W, vir::VIR_OP_OR, vir::VIR_TYPE_I64,
                                         half[0], half[1], 0);
    }
    for (uint32_t q = 0; q < 4; q++) {
        uint32_t every =
            virbuild_elements_insn(W, vir::VIR_OP_VSPLAT, ty, word[q], 0, 0);

        if (q && word[q] == word[0])
            continue; /* (the same word: already in every lane) */
        if (q)
            every = virbuild_elements_insn(
                W, vir::VIR_OP_X86, ty, built, every,
                x64_x86_operator_code("pblendd") |
                    static_cast<uint32_t>(X64_X86_IMMEDIATE) |
                    (3u << (2 * q)) << 16);
        built = every;
    }
    return built;
}

/* whether two values are the same one: the same instruction, or a pure
   conversion or constant made twice from the same operands */
static bool virbuild_elements_same(virbuild_context *V, uint32_t x, uint32_t y)
{
    if (x == y)
        return true;
    const vir::Insn &p = V->insns[x].insn, &q = V->insns[y].insn;

    if (p.op != q.op || p.type != q.type || p.flags != q.flags || p.a != q.a ||
        p.b != q.b || p.c != q.c)
        return false;
    return p.op == vir::VIR_OP_BITCAST || p.op == vir::VIR_OP_EXT ||
           p.op == vir::VIR_OP_TRUNC || p.op == vir::VIR_OP_ICONST ||
           p.op == vir::VIR_OP_FCONST;
}

/* the 256- or 512-bit vector of one value in every element: that value repeated to 64
 * bits, then to every lane; 0 when E's stores are not that */
static uint32_t virbuild_elements_wide(const virbuild_elements_at *W,
                                       const virbuild_elements *E, uint32_t ty)
{
    codegen_context *e = W->context;
    virbuild_context *V = e->vir_builder;
    uint32_t width = E->width[0];

    uint32_t bytes = vir::type_size(ty);
    uint64_t all = 0xffffffffu;

    if (bytes == 64)
        all = ~0ull;
    if (E->covered != all ||
        (width != 1 && width != 2 && width != 4 && width != 8))
        return 0;
    for (uint32_t i = 0; i < bytes; i += width)
        if (E->width[i] != width ||
            !virbuild_elements_same(V, E->value[i], E->value[0]))
            return 0;
    uint32_t type = V->insns[E->value[0]].insn.type;
    uint32_t word = E->value[0];
    int64_t constant;

    if (type == vir::VIR_TYPE_F32 && width == 4) {
        /* a float in every lane: its bits */
        if (V->insns[word].insn.op == vir::VIR_OP_FCONST)
            word = virbuild_constant_integer(
                e, vir::VIR_TYPE_I32,
                static_cast<int64_t>(
                    static_cast<int32_t>(V->insns[word].insn.b)));
        else
            word = virbuild_elements_i32(W, word);
        type = vir::VIR_TYPE_I32;
    }
    if (type != vir::VIR_TYPE_I32 && type != vir::VIR_TYPE_I64)
        return 0;

    /* a value of 1, 2 or 4 bytes not known here: broadcast it as it is */
    if (width < 8 && !virbuild_value_integer_constant(V, word, &constant)) {
        const char *broadcast = "pbroadcastd";

        if (width == 2)
            broadcast = "pbroadcastw";
        else if (width == 1)
            broadcast = "pbroadcastb";
        uint32_t narrow = virbuild_elements_i32(W, word);

        return virbuild_elements_insn(W, vir::VIR_OP_X86, ty, narrow, narrow,
                                      x64_x86_operator_code(broadcast));
    }
    if (width < 8) {
        uint64_t mask = (1ull << 8 * width) - 1, pattern = 1;

        for (uint32_t i = width; i < 8; i += width)
            pattern |= 1ull << 8 * i;
        if (type == vir::VIR_TYPE_I32)
            word = virbuild_elements_insn(W, vir::VIR_OP_EXT, vir::VIR_TYPE_I64,
                                          word, 0, 0);
        word = virbuild_elements_insn(
            W, vir::VIR_OP_AND, vir::VIR_TYPE_I64, word,
            virbuild_constant_integer(e, vir::VIR_TYPE_I64,
                                      static_cast<int64_t>(mask)),
            0);
        word = virbuild_elements_insn(
            W, vir::VIR_OP_MUL, vir::VIR_TYPE_I64, word,
            virbuild_constant_integer(e, vir::VIR_TYPE_I64,
                                      static_cast<int64_t>(pattern)),
            0);
    } else if (type != vir::VIR_TYPE_I64) {
        return 0;
    }
    return virbuild_elements_insn(W, vir::VIR_OP_VSPLAT, ty, word, 0, 0);
}

/* the vector of type ty that E's stores make; 0 when they do not make one */
static uint32_t virbuild_elements_vector(const virbuild_elements_at *W,
                                         const virbuild_elements *E,
                                         uint32_t ty)
{
    codegen_context *e = W->context;
    virbuild_context *V = e->vir_builder;
    uint32_t built = 0;
    uint32_t made = 0;

    if (vir::type_size(ty) > 16) {
        uint32_t same = virbuild_elements_wide(W, E, ty);

        if (same)
            return same;
        return virbuild_elements_blend(W, E, ty);
    }
    if (E->covered != 0xffff)
        return 0;
    if (E->width[0] == 8) {
        if (E->width[8] != 8 ||
            V->insns[E->value[0]].insn.type != vir::VIR_TYPE_I64 ||
            V->insns[E->value[8]].insn.type != vir::VIR_TYPE_I64)
            return 0;
        made = vir::VIR_TYPE_I64X2;
        built = virbuild_elements_insn(W, vir::VIR_OP_VSPLAT, made, E->value[0],
                                       0, 0);
        if (E->value[8] != E->value[0])
            built = virbuild_elements_insn(W, vir::VIR_OP_VINSERT, made, built,
                                           E->value[8], 1);
    } else if (virbuild_elements_one_value(E, 4) &&
               V->insns[E->value[0]].insn.type == vir::VIR_TYPE_F32) {
        made = vir::VIR_TYPE_F32X4;
        built = virbuild_elements_insn(W, vir::VIR_OP_VSPLAT, made, E->value[0],
                                       0, 0);
    } else if (virbuild_elements_one_value(E, 2)) {
        made = vir::VIR_TYPE_I16X8;
        built =
            virbuild_elements_insn(W, vir::VIR_OP_VSPLAT, made,
                                   virbuild_elements_i32(W, E->value[0]), 0, 0);
    } else {
        /* four words, each wholly of stores of one width */
        for (uint32_t at = 0; at < 16; at += 4) {
            uint32_t width = E->width[at];

            if (width != 1 && width != 2 && width != 4)
                return 0;
            for (uint32_t i = 0; i < 4; i += width) {
                if (E->width[at + i] != width)
                    return 0;
                uint32_t vt = V->insns[E->value[at + i]].insn.type;
                if (vt != vir::VIR_TYPE_I32 && vt != vir::VIR_TYPE_I64)
                    return 0;
            }
        }
        made = vir::VIR_TYPE_I32X4;
        built = virbuild_elements_insn(W, vir::VIR_OP_VSPLAT, made,
                                       virbuild_elements_word(W, E, 0), 0, 0);
        bool one = virbuild_elements_word_repeats(E, 4) &&
                   virbuild_elements_word_repeats(E, 8) &&
                   virbuild_elements_word_repeats(E, 12);
        for (uint32_t lane = 1; lane < 4 && !one; lane++)
            built = virbuild_elements_insn(
                W, vir::VIR_OP_VINSERT, made, built,
                virbuild_elements_word(W, E, 4 * lane), lane);
    }
    if (made != ty)
        built = virbuild_elements_insn(W, vir::VIR_OP_BITCAST, ty, built, 0, 0);
    return built;
}

/* the slot q's address operand is in, + 1, and its offset */
static uint32_t virbuild_elements_slot(virbuild_context *V, uint32_t address,
                                       uint64_t *offset)
{
    const vir::Insn *a = &V->insns[virbuild_value_resolve(V, address)].insn;

    if (a->op != vir::VIR_OP_SLOTADDR)
        return 0;
    *offset = a->b | static_cast<uint64_t>(a->c) << 32;
    return a->a + 1;
}

VPRIV bool virbuild_vectors_from_elements(codegen_context *e)
{
    virbuild_context *V = e->vir_builder;
    bool changed = false;

    if (!V->slot_count)
        return false;
    for (uint32_t oi = 0; oi < V->block_order_count; oi++) {
        uint32_t b = V->block_order[oi];
        virbuild_elements E = {};
        uint32_t prev = 0;
        uint32_t zeroed = 0; /* slot + 1 of the last 16-byte memset of 0 */

        for (uint32_t q = V->blocks[b].first_insn; q;
             prev = q, q = V->insns[q].next) {
            vir::Insn in = V->insns[q].insn;
            uint64_t offset = 0;

            if (virbuild_value_resolve(V, q) != q ||
                virbuild_promote_store_is_dead(V, q))
                continue;
            if (in.op == vir::VIR_OP_STORE &&
                !(in.flags & vir::VIR_INSN_FLAG_VOL)) {
                uint32_t slot = virbuild_elements_slot(V, in.a, &offset);
                uint32_t size = virbuild_access_bytes(V, &in);

                if (!slot || size > 8 || offset + size > 64) {
                    /* a vector store, or one that may write any slot */
                    E.slot = 0;
                    zeroed = 0;
                    continue;
                }
                uint64_t bytes = (1u << size) - 1;
                if (zeroed && zeroed != slot)
                    zeroed = 0;
                /* a byte stored twice: what the slot holds is no longer tracked,
                   its zeros neither */
                if (E.slot == slot && (E.covered & bytes << offset))
                    zeroed = 0;
                if (E.slot != slot || (E.covered & bytes << offset)) {
                    E = {};
                    E.slot = slot;
                }
                E.covered |= bytes << offset;
                E.value[offset] = virbuild_value_resolve(V, in.b);
                E.width[offset] = static_cast<uint8_t>(size);
            } else if (in.op == vir::VIR_OP_LOAD &&
                       vir::type_is_vector(in.type)) {
                if (!E.slot ||
                    virbuild_elements_slot(V, in.a, &offset) != E.slot ||
                    offset || (in.flags & vir::VIR_INSN_FLAG_VOL))
                    continue;
                virbuild_elements_at W = {e, b, &prev};
                if (zeroed == E.slot)
                    virbuild_elements_zero_half(e, &E);
                uint32_t value = virbuild_elements_vector(&W, &E, in.type);

                if (value) {
                    V->forward[q] = value;
                    changed = true;
                }
            } else if (vir::opcode_table[in.op].effects &
                       (vir::VIR_EFFECT_W | vir::VIR_EFFECT_C |
                        vir::VIR_EFFECT_A | vir::VIR_EFFECT_F)) {
                /* a memset before the stores begins again; anything else may write */
                int64_t value = 0, bytes = 0;

                E.slot = 0;
                zeroed = 0;
                if (in.op == vir::VIR_OP_MEMSET &&
                    virbuild_value_integer_constant(
                        V, virbuild_value_resolve(V, in.b), &value) &&
                    !value &&
                    virbuild_value_integer_constant(
                        V, virbuild_value_resolve(V, in.c), &bytes) &&
                    bytes >= 16) {
                    uint32_t slot = virbuild_elements_slot(V, in.a, &offset);

                    if (!offset)
                        zeroed = slot;
                }
            }
        }
    }
    return changed;
}
