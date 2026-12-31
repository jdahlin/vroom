/*
 * chunk-commit.c: the object-item stream: write a chunk's items while generating, and replay them into the
 * assembler and ElfObj to make the object (cc_options.emit == 2, `-c`).
 *
 * During generation a chunk is not text but a sequence of items (internal.cppm "object backend": CODEGEN_ITEM_TEXT,
 * CODEGEN_ITEM_CODE, CODEGEN_ITEM_X64, CODEGEN_ITEM_DATA, CODEGEN_ITEM_LABEL, CODEGEN_ITEM_BYTES, CODEGEN_ITEM_SYMBOL_HEADER, CODEGEN_ITEM_FUNCTION_END, CODEGEN_ITEM_OBJECT_SIZE), each a kind, a length
 * and a payload padded to 8 bytes: codegen_item_open/codegen_item_room_need/codegen_item_close build one in the function's text buffer
 * (`direct(e)` says whether this is the object path; otherwise those calls do nothing).  Replay
 * (codegen_commit_chunk, called by tu.c after the chunks are put in order) makes exactly the calls the assembler
 * would make for the text the printer would have produced, so the object is byte-identical to the
 * text path; src/scripts/vcc-asdiff.py checks that.  A failure is reported through elf_error and returns -1,
 * which fails the TU.  Replay is single-threaded per TU.
 */
module;

#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include <array>

#include "common/hack-phase.h"
module codegen;

import :internal;

extern "C++" {

namespace codegen
{

int codegen_commit_fail(CodegenCommitContext *context, const char *msg)
{
    obj::elf_error(context->object, "%s", msg);
    return -1;
}

size_t codegen_item_open(CodegenContext *e, uint32_t kind)
{
    common::Buffer *b = &e->out;
    size_t h = 0;

    if (!codegen_context_is_direct(e))
        return SIZE_MAX;
    common::vtext_need(b, 16);
    b->n = (b->n + 7) & ~static_cast<size_t>(7);
    h = b->n;
    (reinterpret_cast<CodegenItem *>(b->p + h))->kind = kind;
    b->n += sizeof(CodegenItem);
    return h;
}

void codegen_item_close(CodegenContext *e, size_t h)
{
    common::Buffer *b = &e->out;

    if (h == SIZE_MAX)
        return;
    (reinterpret_cast<CodegenItem *>(b->p + h))->length =
        static_cast<uint32_t>(b->n - h - sizeof(CodegenItem));
    common::vtext_need(b, 8);
    while (b->n & 7)
        b->p[b->n++] = 0;
}

void *codegen_item_room_need(CodegenContext *e, size_t n)
{
    void *p = nullptr;

    common::vtext_need(&e->out, n + 8);
    p = e->out.p + e->out.n;
    e->out.n += n;
    return p;
}

/* the assembler's symbol for a reference (named as the printer names it) */
uint32_t codegen_commit_symbol_find(CodegenCommitContext *context, uint32_t ref)
{
    uint32_t *slot = nullptr, i = reference_index(ref), y = 0;

    switch (reference_kind(ref)) {
    case CodegenReferenceSymbol:
        slot = &context->symbol_cache[codegen_symbol_canonical(
            context->compile_context, i)];
        break;
    case CodegenReferenceString:
        slot = &context->string_cache[i];
        break;
    case CodegenReferenceLabel:
        slot = &context->label_cache[i];
        break;
    }
    if (slot && *slot)
        return *slot;
    context->name_buffer.n = 0;
    codegen_reference_name_append(context->compile_context,
                                  &context->name_buffer, ref);
    /* codegen_reference_name_append quotes non-ASCII x86 symbols for the text printer. */
    bool quoted = context->name_buffer.n >= 2 &&
                  context->name_buffer.p[0] == '"' &&
                  context->name_buffer.p[context->name_buffer.n - 1] == '"';
    y = as::symbol_by_name(context->assembler, context->name_buffer.p + quoted,
                           context->name_buffer.n - 2 * quoted);
    if (slot)
        *slot = y;
    return y;
}

static void codegen_commit_zero_append(obj::ElfObj *o, uint32_t frag,
                                       uint64_t n)
{
    if (n)
        obj::elf_fill(o, frag, n, 0);
}

static int codegen_commit_data(CodegenCommitContext *context,
                               const CodegenDataHeader *h)
{
    const auto *rel = reinterpret_cast<const CodegenItemRelocation *>(h + 1);
    const auto *d =
        reinterpret_cast<const uint8_t *>(rel + h->relocation_count);
    obj::ElfObj *o = context->object;
    uint32_t frag = as::fragment_current(context->assembler);
    uint64_t at = 0;

    if (!h->size)
        return 0;
    obj::elf_data(o, frag);
    if (h->zero) {
        obj::elf_fill(o, frag, h->size, 0);
        return 0;
    }
    for (uint32_t k = 0; k <= h->relocation_count; k++) {
        uint64_t end = 0;
        if (k < h->relocation_count) {
            end = rel[k].offset;
        } else {
            end = h->size;
        }

        if (end > at) {
            /* bytes in [at, end): what was initialised, then zeros */
            uint64_t have = 0;
            if (at < h->count) {
                have = (end < h->count ? end : h->count) - at;
            } else {
                have = 0;
            }

            if (have)
                obj::elf_bytes(o, frag, d + at, have);
            codegen_commit_zero_append(o, frag, end - at - have);
            at = end;
        }
        if (k < h->relocation_count) {
            uint32_t sz = 0;
            if (rel[k].size_bytes) {
                sz = rel[k].size_bytes;
            } else {
                sz = 8;
            }
            uint64_t off = obj::elf_frag(o, frag)->size;
            uint8_t *p = obj::elf_grow(o, frag, sz);
            obj::ElfVal v = as::symbol_value(
                context->assembler,
                codegen_commit_symbol_find(context, rel[k].reference),
                rel[k].addend);

            if (rel[k].subtrahend) {
                obj::ElfVal s = as::symbol_value(
                    context->assembler,
                    codegen_commit_symbol_find(context, rel[k].subtrahend - 1),
                    0);

                v.sub = s.add, v.c -= s.c;
            }
            if (!v.add && !v.sub) {
                common::bytes_store(p, static_cast<uint64_t>(v.c),
                                    static_cast<int>(sz));
            } else {
                memset(p, 0, sz);
                uint32_t kind = RAarch64Abs64;
                if (rel[k].image_relative)
                    kind = RVccCoffImgrel32;
                else if (!target_is_x64(context->compile_context)) {
                    if (sz == 4)
                        kind = RAarch64Abs32;
                } else if (sz == 1)
                    kind = RX86648;
                else if (sz == 2)
                    kind = RX866416;
                else if (sz == 4)
                    kind = RX866432;
                else
                    kind = RX866464;
                obj::elf_fixup(o, frag, off, p, kind, v);
            }
            at += sz;
        }
    }
    return 0;
}

static int codegen_commit_symbol_header(CodegenCommitContext *context,
                                        const CodegenSymbolHeader *h)
{
    obj::ElfObj *o = context->object;
    uint32_t y = codegen_commit_symbol_find(
                 context, reference_make(CodegenReferenceSymbol, h->symbol)),
             frag = 0;

    if (h->bind) {
        obj::elf_reg(o, y);
        obj::elf_bind(o, y, h->bind);
        obj::elf_symp(o, y)->flags &= ~obj::EsymTemp;
    }
    if (h->visibility) {
        obj::elf_reg(o, y);
        obj::elf_vis(o, y, h->visibility);
        obj::elf_symp(o, y)->flags &= ~obj::EsymTemp;
    }
    frag = as::fragment_current(context->assembler);
    if (target_is_x64(context->compile_context)) {
        /* x86 alignment participates in branch relaxation, including when
		 * an earlier branch has split the current subsection into frags. */
        context->name_buffer.n = 0;
        common::buffer_format_append(&context->name_buffer, "\t.p2align %u\n",
                                     h->alignment_log2);
        if (as::snippet_assemble(context->assembler, context->name_buffer.p,
                                 context->name_buffer.n))
            return -1;
    } else
        obj::elf_align(o, frag, h->alignment_log2,
                       (obj::elf_sec(o, obj::elf_frag(o, frag)->sec)->flags &
                        obj::ShfExecinstr) != 0,
                       0, 0);
    obj::elf_reg(o, y);
    int type = 0;
    if (h->is_function) {
        type = obj::SttFunc;
    } else {
        type = obj::SttObject;
    }
    obj::elf_type(o, y, type);
    if (as::label_define_symbol(context->assembler, y))
        return -1;
    if (!h->is_function || !context->compile_context->o->debug)
        return 0;
    context->name_buffer.n = 0;
    codegen::function_begin_append(context->compile_context,
                                   &context->name_buffer, h->symbol);
    return as::label_define_symbol(context->assembler,
                                   as::symbol_by_name(context->assembler,
                                                      context->name_buffer.p,
                                                      context->name_buffer.n));
}

static int codegen_commit_function_end(CodegenCommitContext *context,
                                       uint32_t s)
{
    obj::ElfObj *o = context->object;
    uint32_t y = codegen_commit_symbol_find(
                 context, reference_make(CodegenReferenceSymbol, s)),
             l = 0;
    obj::ElfVal a{}, b{};

    context->name_buffer.n = 0;
    common::vtext_string_append(&context->name_buffer, ".Lfe");
    common::vtext_unsigned_append(&context->name_buffer, s);
    l = as::symbol_by_name(context->assembler, context->name_buffer.p,
                           context->name_buffer.n);
    if (as::label_define_symbol(context->assembler, l))
        return -1;
    /* .size s, .Lfe<s>-s: the operands as the expression parser sees them, then folded */
    a = as::symbol_value(context->assembler, l, 0);
    b = as::symbol_value(context->assembler, y, 0);
    if (a.sub || b.sub || (!b.add && b.c))
        return codegen_commit_fail(context, "vcc: unexpected .size operands");
    {
        obj::ElfVal v = {.add = a.add, .sub = b.add, .c = a.c - b.c};
        obj::ElfSym *x = v.add ? obj::elf_symp(o, v.add) : nullptr,
                    *z = v.sub ? obj::elf_symp(o, v.sub) : nullptr;

        if (v.add && v.add == v.sub) {
            v.add = v.sub = 0;
        } else if (x && z && (x->flags & obj::EsymDefined) &&
                   (z->flags & obj::EsymDefined) && x->frag == z->frag) {
            v.c +=
                static_cast<int64_t>(x->value) - static_cast<int64_t>(z->value);
            v.add = v.sub = 0;
        }
        if (!v.add && !v.sub) {
            obj::elf_symp(o, y)->size = static_cast<uint64_t>(v.c);
            obj::elf_symp(o, y)->flags &= ~obj::EsymSizeExpr;
        } else {
            obj::elf_size_expr(o, y, v);
        }
    }
    return 0;
}

static HackPhase h_commit{"commit_chunk"};
/* replay one chunk's items */
int codegen_commit_chunk(CodegenCommitContext *context, const char *p, size_t n)
{
    const char *e = p + n;
    HackIn in_phase{h_commit};
    const HackShapeItem *shape = nullptr;
    as::HackAssembling began{};

    while (p < e) {
        const auto *it = reinterpret_cast<const CodegenItem *>(p);
        const char *q = reinterpret_cast<const char *>(it + 1);
        int r = 0;

        switch (it->kind) {
        case CodegenItemText:
            r = as::snippet_assemble(context->assembler, q, it->length);
            break;
        case CodegenItemX64:
            r = x64_function_commit(context, q, it->length);
            break;
        case CodegenItemCode:
            r = a64_function_commit(
                context, reinterpret_cast<const CodegenCodeHeader *>(q));
            break;
        case CodegenItemData:
            r = codegen_commit_data(
                context, reinterpret_cast<const CodegenDataHeader *>(q));
            break;
        case CodegenItemLabel:
            r = as::label_define_symbol(
                context->assembler,
                codegen_commit_symbol_find(
                    context, *reinterpret_cast<const uint32_t *>(q)));
            break;
        case CodegenItemSymbolHeader:
            r = codegen_commit_symbol_header(
                context, reinterpret_cast<const CodegenSymbolHeader *>(q));
            break;
        case CodegenItemFunctionEnd:
            r = codegen_commit_function_end(
                context, *reinterpret_cast<const uint32_t *>(q));
            break;
        case CodegenItemObjectSize: {
            const auto *z = reinterpret_cast<const CodegenObjectSize *>(q);
            obj::ElfSym *y = obj::elf_symp(
                context->object,
                codegen_commit_symbol_find(
                    context,
                    reference_make(CodegenReferenceSymbol, z->symbol)));

            y->size = z->size;
            y->flags &= ~obj::EsymSizeExpr;
            break;
        }
        case CodegenItemHackShape: {
            shape = reinterpret_cast<const HackShapeItem *>(q);
            const auto *names = reinterpret_cast<const uint32_t *>(shape + 1);
            if (!shape->state->asked) {
                began = as::hack_assembling_begin(context->assembler);
                break;
            }
            if (!shape->state->made) { shape = nullptr; break; }
            std::array<uint32_t, 256> symbols;
            for (uint32_t k = 0; k < shape->count; k++) symbols[k] = codegen_commit_symbol_find(context, names[k]);
            return as::hack_assembled_add(context->assembler, shape->state->made, symbols[0], symbols.data());
        }
        case CodegenItemBytes:
            if (it->length) {
                obj::elf_data(context->object,
                              as::fragment_current(context->assembler));
                obj::elf_bytes(context->object,
                               as::fragment_current(context->assembler), q,
                               it->length);
            }
            break;
        }
        if (r || context->object->has_err || as::is_failed(context->assembler))
            return -1;
        p = q + ((it->length + 7) & ~7u);
    }
    if (shape) {
        const auto *names = reinterpret_cast<const uint32_t *>(shape + 1);
        std::array<uint32_t, 256> symbols;
        for (uint32_t k = 0; k < shape->count; k++) symbols[k] = codegen_commit_symbol_find(context, names[k]);
        shape->state->made = as::hack_assembling_end(context->assembler, began, symbols[0], symbols.data(), shape->count);
        shape->state->asked = true;
    }
    return 0;
}
} // namespace codegen

} // extern "C++"
