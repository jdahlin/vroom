/*
 * data-objects.c: emit one initialised or zero-initialised object (codegen_data_object_emit) or string literal
 * (codegen_string_literal_emit) into the unit's output.
 *
 * codegen_data_initializer_store walks a static initializer (the AST of `{ ... }`, strings, addresses, designators,
 * bit-fields) into e->data, the bytes, and e->rel, the relocations (symbol address plus addend at an
 * offset); a later initializer of the same element wins (codegen_data_relocations_sort).  The bytes then go out as
 * assembler directives in text mode, or as one data item of the object stream (codegen_data_item_append, obj.c) when
 * -c writes the object directly.  Targets differ in the directives and in the section (Mach-O and
 * thread-local layouts); that is decided here, not in the arch
 * directories.  Every symbol the initializer names is recorded with note_ref so that lazily emitted
 * statics it points to get emitted too.  Errors (an object too large, a non-constant initializer)
 * longjmp to e->bail and drop this object only.
 */
module;

#include "port/jump.h"
#include <algorithm>
#include <array>
#include <bit>
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include "common/literal.h"

module codegen;

import :internal;

extern "C++" {

namespace codegen
{

static uint32_t codegen_expression_casts_strip(cc::Unit *c, uint32_t n)
{
    while (ast_node(c, n)->op == cc::AstNodeKind::Cast)
        n = ast_node(c, n)->a;
    return n;
}

/* ---------------- data ---------------- */

static void codegen_data_store(CodegenContext *e, uint64_t off, uint64_t v,
                               int n)
{
    if (off + static_cast<uint64_t>(n) > e->data.n) {
        if (off + static_cast<uint64_t>(n) > e->data.cap)
            codegen_fatal_report(e, 0, "static object too large");
        memset(e->data.p + e->data.n, 0,
               off + static_cast<uint64_t>(n) - e->data.n);
        e->data.n = off + static_cast<uint64_t>(n);
    }
    common::bytes_store(
        static_cast<uint8_t *>(static_cast<void *>(e->data.p)) + off, v, n);
    if (n && off < e->relocation_end) [[unlikely]]
        for (uint32_t j = 0; j < e->relocation_count;
             j++) { /* overwritten: the relocation goes */
            uint64_t end = e->relocations[j].offset + 8;

            if (e->relocations[j].size_bytes)
                end = e->relocations[j].offset + e->relocations[j].size_bytes;
            if (e->relocations[j].offset < off + static_cast<uint64_t>(n) &&
                off < end)
                e->relocations[j].sequence = UINT32_MAX;
        }
}

static void codegen_data_bits_or(CodegenContext *e, uint64_t off, uint8_t bits)
{
    codegen_data_store(e, off, 0, 0);
    if (off >= e->data.n)
        codegen_data_store(e, off, 0, 1);
    e->data.p[off] |= static_cast<char>(bits);
}

/* an n-byte address (8, or 4) */
static void codegen_data_relocation_add(CodegenContext *e, uint64_t off,
                                        uint32_t ref, int64_t add, int n,
                                        bool image_relative = false)
{
    codegen_data_store(e, off, 0, n);
    e->relocations[e->relocation_count] =
        VCC_LITERAL(struct CodegenDataRelocation, off, ref, e->relocation_count,
                    add, 0, n == 8 ? 0 : (uint32_t)n, image_relative);
    e->relocation_count++;
    e->relocation_end =
        std::max(off + static_cast<uint64_t>(n), e->relocation_end);
    codegen_reference_note(e, ref);
}

static void codegen_data_initializer_store(CodegenContext *e, uint64_t off,
                                           cc::AstQualifiedType ty,
                                           uint32_t init)
{
    cc::Unit *c = e->compile_context;
    const cc::Node *x = nullptr;
    /* A node the front end made without a place (the C++ lowering keeps
       places for -g only) reports at the top of the file: name the object. */
    auto not_constant = [&]() {
        if (x->loc)
            codegen_fatal_report(
                e, x->loc,
                "initializer element is not a compile-time constant");
        codegen_fatal_report(
            e, 0, "initializer element of '%s' is not a compile-time constant",
            port::intern_ents[SymbolInfo::of(c, e->data_object, false).name_id]
                .s);
    };
    cc::Value cv{};

    if (!init)
        return;
    x = ast_node(c, init);
    if (x->op == cc::AstNodeKind::Cast &&
        x->cast_kind() == cc::AstCastKind::BitCast) {
        for (uint64_t pos = 0, size = codegen_type_size(c, ty); pos < size;) {
            std::array<unsigned char, 16> bytes;
            std::array<unsigned char, 16> known;
            unsigned len = 0;
            if (size - pos > 16) {
                len = 16;
            } else {
                len = static_cast<unsigned>(size - pos);
            }
            if (!cc::bit_cast_object_read(c, init, pos, len, bytes.data(),
                                          known.data()))
                not_constant();
            for (unsigned i = 0; i < len; i++)
                codegen_data_store(e, off + pos + i, bytes[i] & known[i], 1);
            pos += len;
        }
        return;
    }
    if (x->op == cc::AstNodeKind::Zero)
        return;
    if (codegen_type_is_bool_vector(c, ty) && x->op == cc::AstNodeKind::Cast &&
        x->cast_kind() == cc::AstCastKind::Splat) {
        if (!cc::eval(c, x->a, &cv) || cv.kind != cc::ValueKind::Integer)
            not_constant();
        for (uint64_t k = 0; k < ast_type(c, ty)->n; k++)
            if (cv.i)
                codegen_data_bits_or(e, off + k / 8,
                                     static_cast<uint8_t>(1u << (k % 8)));
        return;
    }
    if (x->op == cc::AstNodeKind::Initializer) {
        const uint32_t *v = &c->lists[x->b];

        if (x->aux == 1) {
            cc::AstQualifiedType et = ast_type(c, ty)->base;
            uint64_t es = codegen_type_size(c, et);

            uint64_t n = 0;

            if (codegen_type_is_bool_vector(c, ty)) {
                for (uint32_t i = 0; i < x->c; i++) {
                    if (!cc::eval(c, v[3 * i + 2], &cv) ||
                        cv.kind != cc::ValueKind::Integer)
                        not_constant();
                    for (uint64_t k = v[3 * i]; k <= v[3 * i + 1]; k++) {
                        uint64_t at = off + k / 8;
                        unsigned m = 1u << (k % 8);
                        codegen_data_bits_or(e, at, 0);
                        unsigned bits =
                            static_cast<unsigned>(e->data.p[at]) & ~m;
                        if (cv.i)
                            bits |= m;
                        e->data.p[at] = static_cast<char>(bits);
                    }
                }
                return;
            }
            for (uint32_t i = 0; i < x->c; i++) {
                for (uint64_t k = v[3 * i]; k <= v[3 * i + 1]; k++)
                    codegen_data_initializer_store(e, off + k * es, et,
                                                   v[3 * i + 2]);
                n = std::max<uint64_t>(v[3 * i + 1] + 1, n);
            }
            if (ast_type(c, ty)->flags & cc::AstTypeFlagIncomplete)
                codegen_data_store(
                    e, off + n * es, 0,
                    0); /* flexible array member: its initialized length counts */
            return;
        }
        {
            const cc::Tag *r = &c->types.tags[ast_type(c, ty)->aux];

            for (uint32_t i = 0; i < x->c && i < r->nfield; i++) {
                const cc::Field *f = &r->f[i];

                if (x->aux == 2 && i != x->a)
                    continue;
                if (!v[i])
                    continue;
                if (f->bitfield) {
                    uint64_t bo = f->off, w = f->width;
                    U128 bits = 0;

                    if (!cc::eval(c, v[i], &cv) ||
                        (cv.kind != cc::ValueKind::Integer &&
                         cv.kind != cc::ValueKind::Bitint))
                        not_constant();
                    /* The per-bit loop truncates to the field width. Keep the
					   full constant so shifts through bit 127 remain defined. */
                    bits = static_cast<U128>(cv.i);
                    for (uint64_t k = 0; k < w; k++) {
                        uint64_t at = off + (bo + k) / 8;
                        auto m = static_cast<uint8_t>(1u << ((bo + k) % 8));

                        codegen_data_bits_or(e, at, 0);
                        e->data.p[at] = static_cast<char>(
                            (e->data.p[at] & ~m) |
                            ((cv.kind == cc::ValueKind::Bitint
                                  ? (k / 32 < cv.nbig &&
                                     ((c->lists[cv.big + k / 32] >> (k % 32)) &
                                      1))
                              : k < 128 ? ((bits >> k) & 1)
                                        : cv.i < 0)
                                 ? m
                                 : 0));
                    }
                    continue;
                }
                codegen_data_initializer_store(e, off + f->off / 8, f->ty,
                                               v[i]);
            }
        }
        return;
    }
    if (x->op == cc::AstNodeKind::Comma) {
        codegen_data_initializer_store(e, off, ty, x->b);
        return;
    }
    {
        uint32_t selected = 0;

        if (cc::initializer_subobject_find(c, init, &selected)) {
            codegen_data_initializer_store(e, off, ty, selected);
            return;
        }
    }
    if (x->op == cc::AstNodeKind::String && codegen_type_is_array(c, ty)) {
        const Cstr *s = &c->strs[x->a];
        uint64_t n = static_cast<uint64_t>(s->n) * s->esz,
                 cap = codegen_type_size(c, ty);

        if (ast_type(c, ty)->flags & cc::AstTypeFlagIncomplete)
            cap = n;
        common::keep_min(n, cap);
        for (uint64_t i = 0; i < n; i++)
            codegen_data_store(e, off + i, static_cast<uint8_t>(s->s[i]), 1);
        return;
    }
    if (x->op == cc::AstNodeKind::CompoundLiteral) {
        codegen_data_initializer_store(e, off, ty, x->a);
        return;
    }
    if (x->op == cc::AstNodeKind::Complex) {
        cc::AstQualifiedType et =
            c->types.tags[ast_type(c, x->ty)->aux].f[0].ty;

        codegen_data_initializer_store(e, off, et, x->a);
        codegen_data_initializer_store(e, off + codegen_type_size(c, et), et,
                                       x->b);
        return;
    }
    if (x->op == cc::AstNodeKind::Cast &&
        x->cast_kind() == cc::AstCastKind::Nop &&
        codegen_type_is_aggregate(c, ty) &&
        !codegen_type_is_bitint_big(c, ty)) {
        codegen_data_initializer_store(e, off, ty, x->a);
        return;
    }
    if (codegen_type_is_aggregate(c, ty) &&
        !codegen_type_is_bitint_big(c, ty)) {
        /* a const aggregate object as the initializer (clang extension) */
        uint32_t m = codegen_expression_casts_strip(c, init);

        if (ast_node(c, m)->op == cc::AstNodeKind::Variable &&
            SymbolInfo::of(c, ast_node(c, m)->a, false).body) {
            codegen_data_initializer_store(
                e, off, ty, SymbolInfo::of(c, ast_node(c, m)->a, false).body);
            return;
        }
        not_constant();
    }
    if (!cc::eval(c, init, &cv))
        not_constant();
    {
        int n = static_cast<int>(codegen_type_size(c, ty));

        switch (cv.kind) {
        case cc::ValueKind::Bitint:
            for (unsigned i = 0; i < cv.nbig; i++)
                codegen_data_store(e, off + 4 * i, c->lists[cv.big + i], 4);
            return;
        case cc::ValueKind::Integer:
            if (codegen_type_is_bitint_big(c, ty)) {
                for (int i = 0; i < n; i += 8)
                    codegen_data_store(
                        e, off + static_cast<uint64_t>(i),
                        i < 16     ? static_cast<uint64_t>(
                                         static_cast<U128>(cv.i) >> (8 * i))
                        : cv.i < 0 ? UINT64_MAX
                                   : 0,
                        8);
                return;
            }
            if (n == 16) {
                codegen_data_store(
                    e, off, static_cast<uint64_t>(static_cast<U128>(cv.i)), 8);
                codegen_data_store(
                    e, off + 8,
                    static_cast<uint64_t>(static_cast<U128>(cv.i) >> 64), 8);
            } else {
                codegen_data_store(e, off, static_cast<uint64_t>(cv.i), n);
            }
            return;
        case cc::ValueKind::Float:
            if (n <= 8 && cv.ld && common::softfloat_is_nan(cv.q)) {
                codegen_data_store(
                    e, off,
                    common::softfloat_nan_storage(
                        cv.q,
                        ast_type_kind(c, ty) == cc::AstTypeKind::Bfloat16 ? 7
                        : n == 2                                          ? 10
                        : n == 4                                          ? 23
                                                                          : 52,
                        ast_type_kind(c, ty) == cc::AstTypeKind::Bfloat16 ? 8
                        : n == 2                                          ? 5
                        : n == 4                                          ? 8
                                                                          : 11),
                    n);
                return;
            }
            if (n == 2) {
                codegen_data_store(
                    e, off,
                    (ast_type_kind(c, ty) == cc::AstTypeKind::Bfloat16
                         ? common::softfloat_to_bfloat16(
                               cv.ld ? cv.q : common::softfloat_of_double(cv.f))
                         : common::softfloat_to_half(
                               cv.ld ? cv.q
                                     : common::softfloat_of_double(cv.f))),
                    2);
            } else if (n == 4) {
                auto f = static_cast<float>(cv.f);
                uint32_t u = 0;

                memcpy(&u, &f, 4);
                codegen_data_store(e, off, u, 4);
            } else {
                uint64_t u = 0;

                if (n == 16 && target_is_x64(c) &&
                    ast_type_kind(c, ty) ==
                        cc::AstTypeKind::
                            LongDouble) { /* x87: 10 bytes, 6 of padding */
                    U128 q = 0;
                    if (cv.ld) {
                        q = cv.q;
                    } else {
                        q = static_cast<U128>(ld_of_d(cv.f));
                    }
                    std::array<uint8_t, 10> xb;
                    uint64_t lo = 0;

                    common::softfloat_to_x87(q, xb.data());
                    memcpy(&lo, xb.data(), 8);
                    codegen_data_store(e, off, lo, 8);
                    codegen_data_store(e, off + 8,
                                       static_cast<uint64_t>(xb[8]) |
                                           static_cast<uint64_t>(xb[9]) << 8,
                                       8);
                    return;
                }
                if (n == 16) {
                    U128 q = 0;
                    if (cv.ld) {
                        q = cv.q;
                    } else {
                        q = static_cast<U128>(ld_of_d(cv.f));
                    }

                    codegen_data_store(e, off, static_cast<uint64_t>(q), 8);
                    codegen_data_store(e, off + 8,
                                       static_cast<uint64_t>(q >> 64), 8);
                    return;
                }
                memcpy(&u, &cv.f, 8);
                codegen_data_store(e, off, u, 8);
            }
            return;
        case cc::ValueKind::Address:
            if (cv.sublabel && (n == 4 || n == 8)) {
                /* label difference: ref - sub, resolved by the assembler */
                codegen_data_store(e, off, 0, n);
                e->relocations[e->relocation_count] = VCC_LITERAL(
                    struct CodegenDataRelocation, off,
                    reference_make(CodegenReferenceLabel, cv.label - 1),
                    e->relocation_count, (int64_t)cv.i,
                    reference_make(CodegenReferenceLabel, cv.sublabel - 1) + 1,
                    (uint32_t)n);
                e->relocation_count++;
                e->relocation_end =
                    std::max(off + static_cast<uint64_t>(n), e->relocation_end);
                codegen_reference_note(
                    e, reference_make(CodegenReferenceLabel, cv.label - 1));
                codegen_reference_note(
                    e, reference_make(CodegenReferenceLabel, cv.sublabel - 1));
                return;
            }
            /* (an address is the target's pointer: four bytes on wasm32) */
            if (n != 8 && !(n == 4 && c->o->target == pp::PpWasm32))
                codegen_fatal_report(
                    e, x->loc, "address initializer for a %d-byte object", n);
            if (cv.label)
                codegen_data_relocation_add(
                    e, off, reference_make(CodegenReferenceLabel, cv.label - 1),
                    static_cast<int64_t>(cv.i), n);
            else if (cv.str)
                codegen_data_relocation_add(
                    e, off, reference_make(CodegenReferenceString, cv.str - 1),
                    static_cast<int64_t>(cv.i), n);
            else {
                codegen_data_relocation_add(
                    e, off,
                    reference_make(CodegenReferenceSymbol,
                                   codegen_symbol_canonical(c, cv.sym)),
                    static_cast<int64_t>(cv.i), n);
            }
            return;
        default:
            not_constant();
        }
    }
}

/* whether x sorts before y: by offset, then the order of the initializers */
static bool codegen_data_relocation_before(const CodegenDataRelocation &x,
                                           const CodegenDataRelocation &y)
{
    if (x.offset != y.offset)
        return x.offset < y.offset;
    return x.sequence < y.sequence;
}

/* sort e->rel by offset; a later initializer for the same element overrides: keep the last */
static void codegen_data_relocations_sort(CodegenContext *e)
{
    uint32_t k = 0;

    std::sort(e->relocations, e->relocations + e->relocation_count,
              codegen_data_relocation_before);
    for (const auto &relocation :
         common::vspan(e->relocations, e->relocation_count)) {
        if (relocation.sequence == UINT32_MAX)
            continue;
        if (k && e->relocations[k - 1].offset == relocation.offset)
            k--;
        e->relocations[k++] = relocation;
    }
    e->relocation_count = k;
}

/* the object backend's data item: what codegen_data_directives_append / .zero would assemble to */
static void codegen_data_item_append(CodegenContext *e, uint64_t size,
                                     bool zero)
{
    size_t h = codegen_item_open(e, CodegenItemData);
    auto *dh = static_cast<CodegenDataHeader *>(
        codegen_item_room_need(e, sizeof(CodegenDataHeader)));
    uint32_t nrel = 0;

    if (zero) {
        *dh = VCC_LITERAL(CodegenDataHeader, .size = size, .zero = 1);
    } else {
        codegen_data_relocations_sort(e);
        while (nrel < e->relocation_count && e->relocations[nrel].offset < size)
            nrel++;
        *dh = VCC_LITERAL(CodegenDataHeader, .size = size,
                          .count = std::min(uint64_t{e->data.n}, size),
                          .relocation_count = nrel);
        memcpy(codegen_item_room_need(e, nrel * sizeof(CodegenItemRelocation)),
               e->relocations, nrel * sizeof(CodegenItemRelocation));
        memcpy(codegen_item_room_need(e, dh->count), e->data.p, dh->count);
    }
    codegen_item_close(e, h);
}

/* the bytes in e->data with e->rel, as directives */
static void codegen_data_directives_append(CodegenContext *e, common::Buffer *b,
                                           uint64_t size)
{
    uint64_t o = 0;
    uint32_t ri = 0;
    const auto *d = reinterpret_cast<const unsigned char *>(e->data.p);

    codegen_data_relocations_sort(e);
    while (o < size) {
        uint64_t end = 0;
        if (ri < e->relocation_count) {
            end = e->relocations[ri].offset;
        } else {
            end = size;
        }

        if (ri < e->relocation_count && o == e->relocations[ri].offset) {
            uint32_t sz = 0;
            if (e->relocations[ri].size_bytes) {
                sz = e->relocations[ri].size_bytes;
            } else {
                sz = 8;
            }

            const char *selected = nullptr;
            if (e->relocations[ri].image_relative) {
                selected = "\t.rva\t";
            } else if (sz == 4) {
                if (has_gnu_directives(e->compile_context)) {
                    selected = "\t.long\t";
                } else {
                    selected = "\t.word\t";
                }
            } else if (has_gnu_directives(e->compile_context)) {
                selected = "\t.quad\t";
            } else {
                selected = "\t.xword\t";
            }
            if (target_is_wasm(e->compile_context))
                wasm_function_type_append(e->compile_context, b,
                                          e->relocations[ri].reference);
            common::vtext_string_append(b, selected);
            codegen_reference_offset_append(e->compile_context, b,
                                            e->relocations[ri].reference,
                                            e->relocations[ri].addend);
            if (e->relocations[ri].subtrahend) {
                common::vtext_char_append(b, '-');
                codegen_reference_name_append(
                    e->compile_context, b, e->relocations[ri].subtrahend - 1);
            }
            common::vtext_char_append(b, '\n');
            o += sz;
            ri++;
            continue;
        }
        while (o < end) {
            uint64_t z = o;

            while (z < end && (z >= e->data.n || !d[z]))
                z++;
            if (z - o >= 8 || z == end) {
                if (z > o) {
                    common::vtext_string_append(b, "\t.zero\t");
                    common::vtext_unsigned_append(b, z - o);
                    common::vtext_char_append(b, '\n');
                }
                o = z;
                continue;
            }
            if (!(o & 7) && o + 8 <= end) {
                uint64_t w = 0;

                /* o < data.n here; past it the bytes are zero, not what the buffer holds */
                unsigned long selected_2 = 0;
                if (o + 8 <= e->data.n) {
                    selected_2 = 8;
                } else {
                    selected_2 = e->data.n - o;
                }
                memcpy(&w, d + o, selected_2);
                if (has_gnu_directives(e->compile_context))
                    common::vtext_string_append(b, "\t.quad\t");
                else
                    common::vtext_string_append(b, "\t.xword\t");
                common::vtext_hex_prefixed_append(b, w);
                common::vtext_char_append(b, '\n');
                o += 8;
                continue;
            }
            common::vtext_string_append(b, "\t.byte\t");
            uint64_t selected_3 = 0;
            if (o < e->data.n) {
                selected_3 = d[o];
            } else {
                selected_3 = 0;
            }
            common::vtext_unsigned_append(b, selected_3);
            common::vtext_char_append(b, '\n');
            o++;
        }
    }
}

bool codegen_type_is_all_const(const cc::Unit *c, cc::AstQualifiedType t)
{
    if (cc::ast_type_qualifiers(t) & cc::AstQualifierConst)
        return true;
    if (codegen_type_is_array(c, t))
        return codegen_type_is_all_const(c, ast_type(c, t)->base);
    return false;
}

bool codegen_initial_scalar_find(const cc::Unit *c, cc::AstQualifiedType *type,
                                 uint32_t *initializer, uint64_t offset,
                                 uint32_t width)
{
    for (;;) {
        if (offset + width > codegen_type_size(c, *type) ||
            (cc::ast_type_qualifiers(*type) & cc::AstQualifierVolatile) ||
            (ast_type(c, *type)->flags & cc::AstTypeFlagAtomic))
            return false;
        const bool is_array = codegen_type_is_array(c, *type);
        if (!is_array && !codegen_type_is_record(c, *type))
            return !offset && codegen_type_size(c, *type) == width;
        const cc::Node *x = nullptr;
        if (*initializer) {
            x = ast_node(c, *initializer);
            if (x->op != cc::AstNodeKind::Initializer ||
                (x->aux == 1) != is_array)
                return false;
        }
        if (is_array) {
            *type = ast_type(c, *type)->base;
            const uint64_t size = codegen_type_size(c, *type);
            if (!size)
                return false;
            const uint64_t k = offset / size;
            offset %= size;
            *initializer = 0;
            /* (low index, high index, value) triples: a later one wins, as the emitter stores them */
            for (uint32_t i = 0; x && i < x->c; i++) {
                const uint32_t *v = &c->lists[x->b + 3 * i];
                if (v[0] <= k && k <= v[1])
                    *initializer = v[2];
            }
            continue;
        }
        const cc::Tag &record = c->types.tags[ast_type(c, *type)->aux];
        const cc::Field *found = nullptr;
        for (uint32_t k = 0; k < record.nfield && !found; k++) {
            const cc::Field &member = record.f[k];
            const uint64_t at = member.off / 8;
            /* (a union's: the one it is initialized by) */
            if ((x && x->aux == 2 && k != x->a) || at > offset ||
                offset + width > at + codegen_type_size(c, member.ty))
                continue;
            found = &member;
            *initializer = 0;
            if (x && k < x->c)
                *initializer = c->lists[x->b + k];
        }
        if (!found || found->bitfield)
            return false;
        *type = found->ty;
        offset -= found->off / 8;
    }
}

/* The elements first .. first+count-1 of a constant array of integers, zero-extended, when
   the unit defines the array with them and nothing can give it other contents: a variable
   defined here (not tentatively, not weak, no alias), every element const and not volatile, of
   element_size bytes, initialized by integer constants (C: an initializer list; C++: the
   object's bytes without a relocation there).  Reads the AST only: no diagnostic, no reference
   noted, none of the emitter's state (VIR's passes ask through vir::SimplifyHost). */
bool codegen_constant_integers_read(CodegenContext *e, uint32_t s,
                                    uint64_t first, uint64_t count,
                                    uint64_t element_size, uint64_t *out)
{
    cc::Unit *c = e->compile_context;
    SymbolInfo y = SymbolInfo::of(c, s, false);

    if (y.kind != cc::AstSymbolKind::Variable ||
        !(y.flags & cc::AstSymbolFlagDefined) ||
        (y.flags & (cc::AstSymbolFlagWeak | cc::AstSymbolFlagThread)) ||
        y.attributes->alias || !codegen_type_is_array(c, y.type) ||
        (ast_type(c, y.type)->flags & cc::AstTypeFlagIncomplete))
        return false;
    cc::AstQualifiedType element = ast_type(c, y.type)->base;
    const int qualifiers =
        cc::ast_type_qualifiers(element) | cc::ast_type_qualifiers(y.type);

    if (!(qualifiers & cc::AstQualifierConst) ||
        (qualifiers & cc::AstQualifierVolatile) ||
        !codegen_type_is_integer(c, element) ||
        codegen_type_is_bitint(c, element) ||
        codegen_type_size(c, element) != element_size || element_size > 8 ||
        first > ast_type(c, y.type)->n ||
        count > ast_type(c, y.type)->n - first)
        return false;
    uint64_t mask = ~0ull;

    if (element_size < 8)
        mask = (1ull << (8 * element_size)) - 1;
    if (y.raw && !y.body) {
        uint64_t start = first * element_size,
                 end = start + count * element_size;

        if (end > y.raw->size)
            return false;
        for (uint32_t i = 0; i < y.raw->relocation_count; i++) {
            const cc::RawRelocation &r = y.raw->relocations[i];

            if (r.offset < end &&
                start < static_cast<uint64_t>(r.offset) + r.size)
                return false;
        }
        for (uint64_t k = 0; k < count; k++) {
            uint64_t v = 0;

            for (uint64_t i = 0; i < element_size; i++)
                v |= static_cast<uint64_t>(
                         y.raw->bytes[start + k * element_size + i])
                     << (8 * i);
            out[k] = v;
        }
        return true;
    }
    if (y.raw || !y.body)
        return false;
    const cc::Node *x = ast_node(c, y.body);

    if (x->op != cc::AstNodeKind::Initializer || x->aux != 1)
        return false;
    const uint32_t *v = &c->lists[x->b];

    for (uint64_t k = 0; k < count; k++)
        out[k] = 0;
    /* (low index, high index, value) triples; a later one wins, as the emitter stores them */
    for (uint32_t i = 0; i < x->c; i++) {
        uint64_t low = v[3 * i], high = v[3 * i + 1];
        cc::Value value{};

        if (high < first || low >= first + count)
            continue;
        if (!v[3 * i + 2] ||
            ast_node(c, v[3 * i + 2])->op == cc::AstNodeKind::Initializer ||
            !cc::eval(c, v[3 * i + 2], &value) ||
            value.kind != cc::ValueKind::Integer)
            return false;
        for (uint64_t k = std::max(low, first); k <= high && k < first + count;
             k++)
            out[k - first] = static_cast<uint64_t>(value.i) & mask;
    }
    return true;
}

void codegen_data_object_emit(CodegenContext *e, uint32_t s)
{
    cc::Unit *c = e->compile_context;
    SymbolInfo y = SymbolInfo::of(c, s, false);
    common::Buffer *b = &e->out;
    size_t start = b->n;
    uint64_t size = codegen_type_size(c, y.type);
    uint32_t align = codegen_symbol_alignment(c, s);
    const Attrs *a = codegen_symbol_attributes(c, s);
    bool zero = false;

    if (VSETJMP(e->bail_jump))
        return;
    e->data.n = 0;
    e->relocation_count = 0, e->relocation_end = 0;
    e->is_reachable = true;
    e->data_object = s;
    if (y.raw) {
        for (uint32_t i = 0; i < y.raw->size; i++)
            codegen_data_store(e, i, y.raw->bytes[i], 1);
        for (uint32_t i = 0; i < y.raw->relocation_count; i++) {
            const cc::RawRelocation &r = y.raw->relocations[i];
            codegen_data_relocation_add(e, r.offset, r.reference, r.addend,
                                        r.size, r.image_relative);
        }
        if (y.raw->before)
            codegen_reference_note(e, y.raw->before);
    }
    if (y.body)
        codegen_data_initializer_store(e, 0, y.type, y.body);
    common::keep_max(size, e->data.n); /* flexible array member initialised */
    if (size == 0 && !y.body && codegen_type_is_array(c, y.type) &&
        (ast_type(c, y.type)->flags & cc::AstTypeFlagIncomplete))
        size = codegen_type_size(
            c, ast_type(c, y.type)->base); /* int x[]; is one element */
    zero = e->relocation_count == 0;
    for (uint64_t i = 0; zero && i < e->data.n; i++)
        zero = !e->data.p[i];
    if (target_is_windows(c)) {
        /* COFF (clang's sections): .data, .bss, .rdata; thread-locals in .tls$, which the
		   linker puts between the CRT's __tls_start and __tls_end; no .type or .size.  -c: the
		   same text, as items the TU's assembler reads in place (codegen_item_open) */
        size_t h = 0;

        if (codegen_context_is_direct(e)) {
            b->n = (b->n + 7) & ~static_cast<size_t>(7);
            start = b->n;
        }
        codegen_symbol_header_append(e, b, s, false,
                                     (y.flags & cc::AstSymbolFlagThread) &&
                                             !a->section
                                         ? "\t.section\t.tls$,\"dw\"\n"
                                     : codegen_type_is_all_const(c, y.type)
                                         ? "\t.section\t.rdata,\"dr\"\n"
                                     : zero ? "\t.bss\n"
                                            : "\t.data\n",
                                     align);
        h = codegen_item_open(e, CodegenItemText);
        if (zero && !e->relocation_count) {
            common::vtext_string_append(b, "\t.zero\t");
            uint64_t selected_5 = 0;
            if (size) {
                selected_5 = size;
            } else {
                selected_5 = 1;
            }
            common::vtext_unsigned_append(b, selected_5);
            common::vtext_char_append(b, '\n');
        } else {
            codegen_data_directives_append(e, b, size);
        }
        codegen_item_close(e, h);
        codegen_chunk_add(e, (static_cast<uint64_t>(s) << 1) | 1, start);
        return;
    }
    if (!a->section && (y.flags & cc::AstSymbolFlagThread) &&
        !target_is_darwin(c)) {
        /* ELF: .tdata/.tbss; code reaches it through A64_OP_TLV (lval.c) */
        const char *sec = nullptr;
        if (zero && !e->relocation_count) {
            sec = "\t.section\t.tbss,\"awT\",@nobits\n";
        } else {
            sec = "\t.section\t.tdata,\"awT\",@progbits\n";
        }

        if (codegen_context_is_direct(e)) {
            size_t h = 0;

            b->n = (b->n + 7) & ~static_cast<size_t>(7);
            start = b->n;
            codegen_symbol_header_append(e, b, s, false, sec, align);
            uint64_t size_2 = 0;
            if (zero && !e->relocation_count) {
                if (size) {
                    size_2 = size;
                } else {
                    size_2 = 1;
                }
            } else {
                size_2 = size;
            }
            codegen_data_item_append(e, size_2, zero && !e->relocation_count);
            h = codegen_item_open(e, CodegenItemObjectSize);
            *static_cast<CodegenObjectSize *>(
                codegen_item_room_need(e, sizeof(CodegenObjectSize))) =
                VCC_LITERAL(CodegenObjectSize, .symbol = s, .size = size);
            codegen_item_close(e, h);
            codegen_chunk_add(e, (static_cast<uint64_t>(s) << 1) | 1, start);
            return;
        }
        codegen_symbol_header_append(e, b, s, false, sec, align);
        if (zero && !e->relocation_count) {
            common::vtext_string_append(b, "\t.zero\t");
            uint64_t selected_6 = 0;
            if (size) {
                selected_6 = size;
            } else {
                selected_6 = 1;
            }
            common::vtext_unsigned_append(b, selected_6);
            common::vtext_char_append(b, '\n');
        } else {
            codegen_data_directives_append(e, b, size);
        }
        common::vtext_string_append(b, "\t.size\t");
        codegen_symbol_name_append(c, b, s);
        common::vtext_string_append(b, ", ");
        common::vtext_unsigned_append(b, size);
        common::vtext_char_append(b, '\n');
        codegen_chunk_add(e, (static_cast<uint64_t>(s) << 1) | 1, start);
        return;
    }
    if (!a->section && (y.flags & cc::AstSymbolFlagThread) &&
        !codegen_context_is_direct(e) && !target_is_darwin(e->compile_context))
        codegen_fatal_report(e, y.location,
                             "thread-local storage is not supported");
    if (!codegen_context_is_direct(e) && target_is_darwin(e->compile_context) &&
        (y.flags & cc::AstSymbolFlagThread)) {
        /* the same TLV layout as text; a64_darwin_text_translate names the sections */
        bool global =
            y.storage != cc::AstStorageClass::Static && !y.local && y.name;

        const char *selected_7 = nullptr;
        if (zero) {
            selected_7 = "\t.section\t.tbss,\"aw\",@nobits\n";
        } else {
            selected_7 = "\t.section\t.tdata,\"aw\",@progbits\n";
        }
        common::vtext_string_append(b, selected_7);
        common::vtext_string_append(b, "\t.p2align\t");
        uint32_t selected_8 = 0;
        if (align) {
            selected_8 = align;
        } else {
            selected_8 = 1;
        }
        common::vtext_unsigned_append(
            b, static_cast<uint64_t>(std::countr_zero(selected_8)));
        common::vtext_char_append(b, '\n');
        codegen_symbol_name_append(c, b, s);
        common::vtext_string_append(b, "$tlv$init:\n");
        if (zero && !e->relocation_count) {
            common::vtext_string_append(b, "\t.zero\t");
            uint64_t selected_9 = 0;
            if (size) {
                selected_9 = size;
            } else {
                selected_9 = 1;
            }
            common::vtext_unsigned_append(b, selected_9);
            common::vtext_char_append(b, '\n');
        } else {
            codegen_data_directives_append(e, b, size);
        }
        common::vtext_string_append(b, "\t.section\t.tlv,\"aw\",@progbits\n");
        if (global) {
            const char *selected_10 = nullptr;
            if ((y.flags & cc::AstSymbolFlagWeak)) {
                selected_10 = "\t.weak\t";
            } else {
                selected_10 = "\t.globl\t";
            }
            common::vtext_string_append(b, selected_10);
            codegen_symbol_name_append(c, b, s);
            common::vtext_char_append(b, '\n');
        }
        common::vtext_string_append(b, "\t.p2align\t3\n");
        codegen_symbol_name_append(c, b, s);
        common::vtext_string_append(
            b, ":\n\t.xword\t__tlv_bootstrap\n\t.xword\t0\n\t.xword\t");
        codegen_symbol_name_append(c, b, s);
        common::vtext_string_append(b, "$tlv$init\n");
        codegen_chunk_add(e, (static_cast<uint64_t>(s) << 1) | 1, start);
        return;
    }
    if (codegen_context_is_direct(e) && (y.flags & cc::AstSymbolFlagThread)) {
        /*
		 * Darwin TLV: the initial value in __thread_data/__thread_bss under
		 * a local label, the symbol itself on a descriptor in
		 * __thread_vars: { __tlv_bootstrap, 0, initial value }.
		 */
        size_t h = 0;
        bool global =
            y.storage != cc::AstStorageClass::Static && !y.local && y.name;

        b->n = (b->n + 7) & ~static_cast<size_t>(7);
        start = b->n;
        h = codegen_item_open(e, CodegenItemText);
        const char *selected_11 = nullptr;
        if (zero) {
            selected_11 = "\t.section\t.tbss,\"aw\",@nobits\n";
        } else {
            selected_11 = "\t.section\t.tdata,\"aw\",@progbits\n";
        }
        common::vtext_string_append(b, selected_11);
        common::vtext_string_append(b, "\t.p2align\t");
        uint32_t selected_12 = 0;
        if (align) {
            selected_12 = align;
        } else {
            selected_12 = 1;
        }
        common::vtext_unsigned_append(
            b, static_cast<uint64_t>(std::countr_zero(selected_12)));
        common::vtext_char_append(b, '\n');
        codegen_symbol_name_append(c, b, s);
        common::vtext_string_append(b, "$tlv$init:\n");
        codegen_item_close(e, h);
        uint64_t size_3 = 0;
        if (zero && !e->relocation_count) {
            if (size) {
                size_3 = size;
            } else {
                size_3 = 1;
            }
        } else {
            size_3 = size;
        }
        codegen_data_item_append(e, size_3, zero && !e->relocation_count);
        h = codegen_item_open(e, CodegenItemText);
        common::vtext_string_append(b, "\t.section\t.tlv,\"aw\",@progbits\n");
        if (global) {
            const char *selected_13 = nullptr;
            if ((y.flags & cc::AstSymbolFlagWeak)) {
                selected_13 = "\t.weak\t";
            } else {
                selected_13 = "\t.globl\t";
            }
            common::vtext_string_append(b, selected_13);
            codegen_symbol_name_append(c, b, s);
            common::vtext_char_append(b, '\n');
        }
        common::vtext_string_append(b, "\t.p2align\t3\n");
        codegen_symbol_name_append(c, b, s);
        common::vtext_string_append(
            b, ":\n\t.xword\t__tlv_bootstrap\n\t.xword\t0\n\t.xword\t");
        codegen_symbol_name_append(c, b, s);
        common::vtext_string_append(b, "$tlv$init\n");
        codegen_item_close(e, h);
        codegen_chunk_add(e, (static_cast<uint64_t>(s) << 1) | 1, start);
        return;
    }
    /* Relocated ELF constants must be writable until the dynamic loader has
	   applied their relocations; RELRO protects them afterwards. */
    const char *constant_section = nullptr;
    if (e->relocation_count && c->o->pic && !target_is_darwin(c)) {
        constant_section = "\t.section\t.data.rel.ro,\"aw\",@progbits\n";
    } else {
        constant_section = "\t.section\t.rodata,\"a\",@progbits\n";
    }
    /* (WebAssembly: the header reads the name alone) */

    if (codegen_context_is_direct(e)) {
        size_t h = 0;

        b->n = (b->n + 7) & ~static_cast<size_t>(7);
        start = b->n;
        codegen_symbol_header_append(e, b, s, false,
                                     codegen_type_is_all_const(c, y.type)
                                         ? constant_section
                                     : zero ? "\t.bss\n"
                                            : "\t.data\n",
                                     align);
        uint64_t size_4 = 0;
        if (zero && !e->relocation_count) {
            if (size) {
                size_4 = size;
            } else {
                size_4 = 1;
            }
        } else {
            size_4 = size;
        }
        codegen_data_item_append(e, size_4, zero && !e->relocation_count);
        h = codegen_item_open(e, CodegenItemObjectSize);
        *static_cast<CodegenObjectSize *>(
            codegen_item_room_need(e, sizeof(CodegenObjectSize))) =
            VCC_LITERAL(CodegenObjectSize, .symbol = s, .size = size);
        codegen_item_close(e, h);
        codegen_chunk_add(e, (static_cast<uint64_t>(s) << 1) | 1, start);
        return;
    }
    codegen_symbol_header_append(e, b, s, false,
                                 codegen_type_is_all_const(c, y.type)
                                     ? constant_section
                                 : zero ? "\t.bss\n"
                                        : "\t.data\n",
                                 align);
    if (zero && !e->relocation_count) {
        if (a->section && !strncmp(c->strs[a->section - 1].s, ".bss", 4)) {
            common::vtext_string_append(b, "\t.zero\t");
            uint64_t selected_14 = 0;
            if (size) {
                selected_14 = size;
            } else {
                selected_14 = 1;
            }
            common::vtext_unsigned_append(b, selected_14);
            common::vtext_char_append(b, '\n');
        } else {
            common::vtext_string_append(b, "\t.zero\t");
            uint64_t selected_15 = 0;
            if (size) {
                selected_15 = size;
            } else {
                selected_15 = 1;
            }
            common::vtext_unsigned_append(b, selected_15);
            common::vtext_char_append(b, '\n');
        }
    } else {
        codegen_data_directives_append(e, b, size);
    }
    common::vtext_string_append(b, "\t.size\t");
    codegen_symbol_name_append(c, b, s);
    common::vtext_string_append(b, ", ");
    common::vtext_unsigned_append(b, size);
    common::vtext_char_append(b, '\n');
    codegen_chunk_add(e, (static_cast<uint64_t>(s) << 1) | 1, start);
}

static_assert(cc::ast_reference_string(5) ==
              reference_make(CodegenReferenceString, 5));

void codegen_string_literal_emit(CodegenContext *e, uint32_t i)
{
    cc::Unit *c = e->compile_context;
    const Cstr *s = &c->strs[i];
    common::Buffer *b = &e->out;
    size_t start = b->n;
    bool nul = false;
    uint64_t n = static_cast<uint64_t>(s->n) * s->esz;

    /* SHF_STRINGS splits at zero code units, including wide ones.
	   Only the final terminator may be merged independently. */
    for (uint64_t k = 0; k + s->esz < n; k += s->esz) {
        uint32_t unit = 0;

        memcpy(&unit, s->s + k, s->esz);
        if (!unit) {
            nul = true;
            break;
        }
    }
    if (codegen_context_is_direct(e) &&
        !target_is_windows(
            c)) { /* (COFF: the text below, assembled in place) */
        size_t h = 0;
        uint32_t ref = reference_make(CodegenReferenceString, i);
        bool asciz = s->esz == 1 && !nul;
        uint64_t m = 0;
        if (asciz) {
            if (n) {
                m = n - 1;
            } else {
                m = 0;
            }
        } else {
            m = n;
        }
        char *q = nullptr;

        b->n = (b->n + 7) & ~static_cast<size_t>(7);
        start = b->n;
        h = codegen_item_open(e, CodegenItemText);
        if (nul)
            common::vtext_string_append(
                b, "\t.section\t.rodata,\"a\",@progbits\n");
        else
            common::buffer_format_append(
                b, "\t.section\t.rodata.str%u.%u,\"aMS\",@progbits,%u\n",
                s->esz, s->esz, s->esz);
        if (s->esz > 1)
            common::buffer_format_append(b, "\t.p2align\t%d\n",
                                         s->esz == 2 ? 1 : 2);
        codegen_item_close(e, h);
        h = codegen_item_open(e, CodegenItemLabel);
        memcpy(codegen_item_room_need(e, 4), &ref, 4);
        codegen_item_close(e, h);
        h = codegen_item_open(e, CodegenItemBytes);
        q = static_cast<char *>(codegen_item_room_need(e, m + asciz));
        memcpy(q, s->s, m);
        if (asciz)
            q[m] = 0;
        codegen_item_close(e, h);
        codegen_chunk_add(e, (static_cast<uint64_t>(1) << 62) | i, start);
        return;
    }
    size_t th = SIZE_MAX;

    if (codegen_context_is_direct(e)) { /* (COFF -c: the text as an item) */
        b->n = (b->n + 7) & ~static_cast<size_t>(7);
        start = b->n;
        th = codegen_item_open(e, CodegenItemText);
    }
    if (target_is_wasm(c))
        common::buffer_format_append(
            b, "\t.section\t.rodata..L.str.%u,\"\",@\n", i);
    else if (target_is_windows(c))
        common::vtext_string_append(b, "\t.section\t.rdata,\"dr\"\n");
    else if (nul)
        common::vtext_string_append(b, "\t.section\t.rodata,\"a\",@progbits\n");
    else
        common::buffer_format_append(
            b, "\t.section\t.rodata.str%u.%u,\"aMS\",@progbits,%u\n", s->esz,
            s->esz, s->esz);
    if (s->esz > 1)
        common::buffer_format_append(b, "\t.p2align\t%d\n",
                                     s->esz == 2 ? 1 : 2);
    common::vtext_string_append(b, ".L.str.");
    common::vtext_unsigned_append(b, i);
    common::vtext_string_append(b, ":\n");
    if (s->esz == 1 && !nul) {
        common::vtext_string_append(b, "\t.asciz\t\"");
        for (uint64_t k = 0; k + 1 < n; k++) {
            auto ch = static_cast<unsigned char>(s->s[k]);

            if (ch == '"' || ch == '\\') {
                common::vtext_char_append(b, '\\');
                common::vtext_char_append(b, static_cast<char>(ch));
            } else if (ch >= 32 && ch < 127) {
                common::vtext_char_append(b, static_cast<char>(ch));
            } else {
                common::vtext_char_append(b, '\\');
                common::vtext_char_append(b,
                                          static_cast<char>('0' + (ch >> 6)));
                common::vtext_char_append(
                    b, static_cast<char>('0' + ((ch >> 3) & 7)));
                common::vtext_char_append(b, static_cast<char>('0' + (ch & 7)));
            }
        }
        common::vtext_string_append(b, "\"\n");
    } else {
        for (uint64_t k = 0; k < n; k += s->esz) {
            uint32_t v = 0;

            memcpy(&v, s->s + k, s->esz);
            const char *selected = nullptr;
            if (s->esz == 1) {
                selected = "\t.byte\t";
            } else if (s->esz == 2) {
                selected = "\t.short\t";
            } else if (has_gnu_directives(c)) {
                selected = "\t.long\t";
            } else {
                selected = "\t.word\t";
            }
            common::vtext_string_append(b, selected);
            common::vtext_unsigned_append(b, v);
            common::vtext_char_append(b, '\n');
        }
    }
    /* (WebAssembly's linker lays a data symbol out by its size) */
    if (target_is_wasm(c))
        common::buffer_format_append(b, "\t.size\t.L.str.%u, %llu\n", i,
                                     static_cast<unsigned long long>(n));
    if (th != SIZE_MAX)
        codegen_item_close(e, th);
    codegen_chunk_add(e, (static_cast<uint64_t>(1) << 62) | i, start);
}
} // namespace codegen

} // extern "C++"
