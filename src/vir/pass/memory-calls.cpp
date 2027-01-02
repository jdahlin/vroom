/*
 * memory-calls (from -O1): the C library's memcpy, memmove and memset of a few bytes in place, and its checked
 * forms without the check that cannot fail.
 *
 *     call @__memcpy_chk (v0, v1, 8, -1)    =>    memcpy v0, v1, 8
 *     call @memmove (v0, v1, 8)             =>    v2 = load.8 v1;  store.8 v0, v2
 *     call @__memset_chk (v0, 0, v2, -1)    =>    call @memset (v0, 0, v2)
 *     call @__strcpy_chk (v0, v1, -1)       =>    call @strcpy (v0, v1)
 *
 * With _FORTIFY_SOURCE, which distributions turn on, every memcpy of a program is the checked one, whose last
 * argument is the size of the object written to: -1 where it is not known.
 *
 * As a call each of them costs what its caller keeps in registers, and takes the address of a local.
 * The row stands in front of the first promotion of slots, once more where the simplifier has found
 * lengths that were no constants (an inlined constructor's, of an initializer list), and once more behind
 * constant-questions, which answers what an object's size is.
 */
#include "../vir-internal.h"
#include "common/scoped-cleanup.h"
#include "library-calls.h"
#include "vir/alias.h"
#include "vir/edit.h"
#include "vir/pass.h"
#include "vir/target-traits.h"
#include <algorithm>
#include <array>

namespace vir
{

namespace
{

constexpr uint64_t COPY_BYTES_MAX = 128, ZERO_BYTES_MAX = 256;
/* of a memmove, or a memset of another byte than 0: loads and stores of words */
constexpr uint64_t WORDS_BYTES_MAX = 32;

/* what a call is */
struct MemoryCall {
    enum class Form : uint8_t {
        None, /* it stays */
        Copy,
        Move,
        Zero,
        Fill,
        Unchecked /* the function without the check */
    };
    Form form = Form::None;
    vir::LibraryFunction function = vir::LibraryFunction::None;
    uint64_t bytes = 0;
    /* Unchecked: the symbol, and the arguments that it takes */
    uint32_t callee = 0, argument_count = 3;
};

/* the function that a checked one calls, the function itself for the others */
vir::LibraryFunction unchecked(vir::LibraryFunction function)
{
    using enum vir::LibraryFunction;
    switch (function) {
    case MemcpyChecked:
        return Memcpy;
    case MemmoveChecked:
        return Memmove;
    case MemsetChecked:
        return Memset;
    default:
        return function;
    }
}

bool is_word(const vir::Function *f, uint32_t v)
{
    return f->insns[v].type == vir::Type::I64 ||
           f->insns[v].type == vir::Type::Ptr;
}

/* whether the check of a call with these arguments (their count, then each), the last the room there
   is and the one before it, if `has_length`, how much is written, cannot fail */
bool check_passes(const vir::Function *f, const uint32_t *list, bool has_length)
{
    int64_t bytes = 0, room = 0;
    if (!vir::alias::integer_constant(f, list[list[0]], &room))
        return false;
    if (vir::target_traits(f).pointer_bytes == 4)
        room = static_cast<int32_t>(room);
    /* (what does not fit is the library's to report) */
    return room == -1 ||
           (has_length &&
            vir::alias::integer_constant(f, list[list[0] - 1], &bytes) &&
            static_cast<uint64_t>(bytes) <= static_cast<uint64_t>(room));
}

/* a checked function of strings: the compiler knows their names */
MemoryCall string_call(const vir::Function *f, const vir::PassContext *ctx,
                       const vir::Insn &in)
{
    MemoryCall call;
    const vir::Insn &callee = f->insns[in.a];
    const uint32_t *list = &f->extra[in.c];

    if (callee.op != vir::Op::Symaddr || !ctx->simplify_host || list[0] < 3 ||
        list[0] > 4 || !check_passes(f, list, list[0] == 4))
        return call;
    call.callee = ctx->simplify_host->function_unchecked(
        ctx->simplify_host->host, callee.a);
    if (call.callee != vir::NO_LIBRARY_SYMBOL) {
        call.form = MemoryCall::Form::Unchecked;
        call.argument_count = list[0] - 1;
    }
    return call;
}

MemoryCall memory_call(const vir::Function *f, const vir::PassContext *ctx,
                       uint32_t q)
{
    using Form = MemoryCall::Form;
    const vir::Insn &in = f->insns[q];
    MemoryCall call;

    if (in.op != vir::Op::Call ||
        (in.type != vir::Type::Void && !is_word(f, q)))
        return call;
    const vir::LibraryFunction called = library_function_called(f, ctx, in);
    call.function = unchecked(called);
    const bool is_set = call.function == vir::LibraryFunction::Memset;
    if (!is_set && call.function != vir::LibraryFunction::Memcpy &&
        call.function != vir::LibraryFunction::Memmove)
        return string_call(f, ctx, in);
    const bool is_checked = called != call.function;
    const uint32_t *list = &f->extra[in.c];
    if (list[0] != 3u + is_checked || !is_word(f, list[1]) ||
        (!is_set && !is_word(f, list[2])) ||
        f->insns[list[3]].type != vir::Type::I64)
        return call;
    int64_t bytes = 0;
    const bool is_known = vir::alias::integer_constant(f, list[3], &bytes);
    if (is_checked && !check_passes(f, list, true))
        return call;
    call.bytes = static_cast<uint64_t>(bytes);
    if (is_known) {
        int64_t byte = 1;
        if (!is_set) {
            if (call.function == vir::LibraryFunction::Memcpy &&
                call.bytes <= COPY_BYTES_MAX)
                call.form = Form::Copy;
            else if (call.bytes <= WORDS_BYTES_MAX)
                call.form = Form::Move;
        } else if (vir::alias::integer_constant(f, list[2], &byte) &&
                   !(byte & 255)) {
            if (call.bytes <= ZERO_BYTES_MAX)
                call.form = Form::Zero;
        } else if (call.bytes <= WORDS_BYTES_MAX) {
            call.form = Form::Fill;
        }
    }
    if (call.form == Form::None && is_checked) {
        call.callee = library_symbol(ctx, call.function, false);
        if (call.callee != vir::NO_LIBRARY_SYMBOL)
            call.form = Form::Unchecked;
    }
    return call;
}

struct Rewriter {
    vir::Editor *ed = nullptr;
    uint32_t at = 0; /* the call */
    bool is_result_read = false;

    uint32_t insn(vir::Op op, vir::Type type, uint32_t a, uint32_t b = 0,
                  uint32_t c = 0, uint16_t flags = 0) const
    {
        return ed->insert(
            {.op = op, .type = type, .flags = flags, .a = a, .b = b, .c = c},
            at);
    }
    uint32_t number(vir::Type type, uint64_t k) const
    {
        return insn(vir::Op::Iconst, type, 0, static_cast<uint32_t>(k),
                    static_cast<uint32_t>(k >> 32));
    }
    uint32_t pointer(uint32_t v) const
    {
        if (ed->f->insns[v].type == vir::Type::Ptr)
            return v;
        return insn(vir::Op::I2p, vir::Type::Ptr, v);
    }
    uint32_t repeated(uint32_t byte, vir::Type type) const;
    void words(const MemoryCall &call, uint32_t to, uint32_t second) const;
    void call_unchecked(const MemoryCall &call) const;
    void rewrite(const MemoryCall &call) const;
};

/* the low 8 bits of `byte` in each byte of a word */
uint32_t Rewriter::repeated(uint32_t byte, vir::Type type) const
{
    constexpr uint64_t ones = UINT64_C(0x0101010101010101);
    const vir::Function *f = ed->f;
    const vir::Insn in = f->insns[byte];
    int64_t k = 0;

    if (vir::alias::integer_constant(f, byte, &k)) {
        uint64_t word = ones * (static_cast<uint64_t>(k) & 255);
        if (type == vir::Type::I32)
            word &= UINT32_MAX;
        return number(type, word);
    }
    /* (the sum of the byte at each place: only the lowest has to be clean above it) */
    if (in.type != type) {
        if (type == vir::Type::I32)
            byte = insn(vir::Op::Trunc, type, byte);
        else
            byte = insn(vir::Op::Ext, type, byte, 0, 0, 2);
    }
    return insn(vir::Op::Mul, type,
                insn(vir::Op::And, type, byte, number(type, 255)),
                number(type, ones & (type == vir::Type::I32 ? UINT32_MAX
                                                            : UINT64_MAX)));
}

/* a move or a fill by words of one width, the last of which may lie over the one before it; a move
   loads all of them before it stores one, since the two may overlap */
void Rewriter::words(const MemoryCall &call, uint32_t to, uint32_t second) const
{
    constexpr uint64_t most = WORDS_BYTES_MAX / 8;
    std::array<uint32_t, most> value = {};
    uint16_t width_log2 = 3;

    if (!call.bytes)
        return;
    while (uint64_t{1} << width_log2 > call.bytes)
        width_log2--;
    const uint64_t width = uint64_t{1} << width_log2,
                   count = (call.bytes + width - 1) / width;
    const vir::Type type = width == 8 ? vir::Type::I64 : vir::Type::I32;

    if (call.form == MemoryCall::Form::Fill)
        value.fill(repeated(second, type));
    for (uint64_t i = 0; i < count && call.form == MemoryCall::Form::Move; i++)
        value[i] = insn(vir::Op::Load, type,
                        vir::address_past(*ed, second,
                                          static_cast<int64_t>(std::min(
                                              i * width, call.bytes - width)),
                                          at),
                        0, 0, width_log2);
    for (uint64_t i = 0; i < count; i++)
        insn(vir::Op::Store, vir::Type::Void,
             vir::address_past(
                 *ed, to,
                 static_cast<int64_t>(std::min(i * width, call.bytes - width)),
                 at),
             value[i], 0, width_log2);
}

/* the call again, of the function without the check and without its last argument */
void Rewriter::call_unchecked(const MemoryCall &call) const
{
    vir::Function *f = ed->f;
    vir::Insn in = f->insns[at];
    const uint32_t *list = &f->extra[in.c], *signature = &f->extra[in.b];
    const uint32_t count = call.argument_count;
    std::array<uint32_t, 4> arguments = {count};
    /* (two words for the result and for each argument) */
    std::array<uint32_t, 9> shorter = {};

    for (uint32_t k = 1; k <= count; k++)
        arguments[k] = ed->resolve(list[k]);
    std::copy_n(signature, 3 + 2 * count, shorter.begin());
    shorter[0] = vir::signature_header(count, false) |
                 (signature[0] & vir::SIGNATURE_MS);
    in.a = insn(vir::Op::Symaddr, vir::Type::Ptr, call.callee);
    in.b = vir::extra_add(f, shorter.data(), 3 + 2 * count);
    in.c = vir::extra_add(f, arguments.data(), 1 + count);
    ed->replace(at, ed->insert(in, at));
}

void Rewriter::rewrite(const MemoryCall &call) const
{
    if (call.form == MemoryCall::Form::Unchecked) {
        call_unchecked(call);
        return;
    }
    const vir::Insn in = ed->f->insns[at];
    const uint32_t result = ed->resolve(ed->f->extra[in.c + 1]);
    const uint32_t to = pointer(result);
    uint32_t second = ed->resolve(ed->f->extra[in.c + 2]);

    if (call.form == MemoryCall::Form::Zero) {
        if (call.bytes)
            insn(vir::Op::Memset, vir::Type::Void, to,
                 number(vir::Type::I32, 0), number(vir::Type::I64, call.bytes));
    } else if (call.form == MemoryCall::Form::Copy) {
        if (call.bytes)
            insn(vir::Op::Memcpy, vir::Type::Void, to, pointer(second),
                 number(vir::Type::I64, call.bytes));
    } else {
        if (call.form == MemoryCall::Form::Move)
            second = pointer(second);
        words(call, to, second);
    }
    if (in.type == vir::Type::Ptr)
        ed->replace(at, to);
    else if (in.type == vir::Type::I64 && is_result_read)
        ed->replace(at, ed->f->insns[result].type == vir::Type::I64
                            ? result
                            : insn(vir::Op::P2i, in.type, result));
}

} // namespace

vir::LibraryFunction library_function_find(const char *name, size_t length)
{
    for (const NamedFunction &known : named_functions)
        if (strlen(known.name) == length && !memcmp(name, known.name, length))
            return known.function;
    if (const vir::MathFunction *m = vir::math_function_find(name, length))
        return m->function;
    if (const vir::RoundingFunction *r =
            vir::rounding_function_find(name, length))
        return r->function;
    return vir::LibraryFunction::None;
}

bool memory_calls_run(vir::Function *f, vir::PassContext *ctx)
{
    using Form = MemoryCall::Form;
    uint32_t q = f->constant_count;
    while (q < f->insn_count && memory_call(f, ctx, q).form == Form::None)
        q++;
    if (q == f->insn_count)
        return false;
    /* (C's calls have an integer for the pointer: made for no one, it would be one that escapes) */
    common::AutoFree uses =
        static_cast<uint32_t *>(calloc(f->insn_count, sizeof(uint32_t)));
    if (!uses)
        return false;
    for (uint32_t v = 0; v < f->insn_count; v++) {
        vir::OperandIterator it = vir::operand_iterator(f, &f->insns[v], false);
        while (const uint32_t *p = vir::operand_iterator_next(&it))
            uses[*p]++;
    }
    vir::Editor ed(f);
    for (uint32_t b = 0; b < f->block_count; b++) {
        const vir::Block old = f->blocks[b];
        const uint32_t end = old.first + old.insn_count;
        uint32_t i = old.first;
        while (i < end && memory_call(f, ctx, i).form == Form::None)
            i++;
        if (i == end)
            continue;
        ed.block_restart(b);
        for (i = old.first; i < end; i++) {
            const MemoryCall call = memory_call(f, ctx, i);
            if (call.form == Form::None) {
                ed.copy(i);
                continue;
            }
            Rewriter{.ed = &ed, .at = i, .is_result_read = uses[i] != 0}
                .rewrite(call);
            ctx->changes++;
        }
    }
    return ed.finish();
}

} // namespace vir
