/* vcc front end: the builtins of an object's address: __builtin_align_up, _align_down and _is_aligned, __builtin_launder, __builtin_clear_padding and __builtin_alloca_with_align, as bodies (builtin-body.cpp) */
module;

#include <array>
#include <stdint.h>
#include <stdio.h>
#include "common/buffer.h"
#include "common/int128.h"
#include "common/owned-array.h"
#include "common/print.h"
#include "common/span.h"
#include "common/vector.h"

module cc;

import :internal;

extern "C++" {

namespace cc
{

/* the constant alignment `value` of an operand of `bits` bits; false: an
   error was reported */
static bool alignment_check(Context *c, const Builtin *b, uint32_t argument,
                            const Value &value, unsigned bits)
{
    const diag::Span range = node_range(c, argument);
    const diag::Spans ranges = common::vspan(&range, 1);
    const auto asked = static_cast<common::UInt128>(value.i);
    const bool is_signed = type_is_signed(c, node_at(c, argument)->ty);
    if (asked == 0 || (is_signed && value.i < 0)) {
        report(c, "error", range.b, ranges, {},
               "requested alignment must be 1 or greater");
        return false;
    }
    if (bits <= 64 && asked > uint64_t{1} << (bits - 1)) {
        report(c, "error", range.b, ranges, {},
               "requested alignment must be %llu or smaller",
               1ULL << (bits - 1));
        return false;
    }
    if (asked & (asked - 1)) {
        report(c, "error", range.b, ranges, {},
               "requested alignment is not a power of 2");
        return false;
    }
    if (asked == 1 && b->id == BuiltinId::IsAligned)
        (void)report_warning(c, diag::warning_of("tautological-compare"),
                             range.b, ranges, {},
                             "the result of checking whether a value is "
                             "aligned to 1 byte is always true");
    else if (asked == 1)
        (void)report_warning(c, diag::warning_of("tautological-compare"),
                             range.b, ranges, {},
                             "aligning a value to 1 byte is a no-op");
    return true;
}

/* __builtin_align_up(x, alignment) and its like: x an integer or a pointer
   to an object, the result of its type */
uint32_t builtin_align_build(Context *c, const Builtin *b, uint32_t loc)
{
    IdList args;
    builtin_arguments_parse(c, &args);
    if (args.size() != 2) {
        builtin_arity_check(c, loc, 2, &args);
        return node_error_new(c, loc);
    }
    const AstQualifiedType written = node_at(c, args[0])->ty;
    for (uint32_t &arg : args) {
        arg = conversion_decay(c, arg);
        if (node_is_error(c, arg))
            return arg;
    }
    const AstQualifiedType t = ast_type_unqualified(node_at(c, args[0])->ty);
    const AstQualifiedType by = node_at(c, args[1])->ty;
    const bool pointer = type_is_pointer(c, t);
    const AstTypeKind kind = type_kind(c, t);
    if (!(pointer && !type_is_function(c, type_at(c, t)->base)) &&
        !(type_is_integer(c, t) && kind != AstTypeKind::Bool &&
          kind != AstTypeKind::Enum)) {
        report_error(c, node_range(c, args[0]).b,
                     "operand of type '%s' where arithmetic or pointer type is "
                     "required",
                     tyname(c, written));
        return node_error_new(c, loc);
    }
    if (!type_is_integer(c, by) || type_kind(c, by) == AstTypeKind::Bool) {
        report_error(c, node_range(c, args[1]).b,
                     "used type '%s' where integer is required", tyname(c, by));
        return node_error_new(c, loc);
    }
    const auto bits = static_cast<unsigned>(type_size(c, t) * 8);
    Value alignment{};
    const bool constant = constant_eval(c, args[1], &alignment) &&
                          alignment.kind == ValueKind::Integer;
    if (constant && !alignment_check(c, b, args[1], alignment, bits))
        return node_error_new(c, loc);
    /* the address of a static object aligned as much: a constant */
    Value address{};
    std::array<BodyArgument, 2> bound = {
        {{.name = "__a", .value = args[0], .is_operand = false},
         {.name = "__b", .value = args[1], .is_operand = false}}};
    std::array<char, 320> text;
    if (pointer && constant && constant_eval(c, args[0], &address) &&
        address.kind == ValueKind::Address && address.sym) {
        const Sym &object = c->syms[address.sym];
        uint32_t known = type_alignment(c, object.ty);
        common::keep_max(known, object.align);
        const I128 past = address.i & (alignment.i - 1);
        if (!type_is_function(c, object.ty) && alignment.i <= known) {
            if (b->id == BuiltinId::IsAligned)
                return node_integer_new(c, past == 0,
                                        type_basic(AstTypeKind::Bool), loc);
            I128 move = -past;
            if (past && b->id == BuiltinId::AlignUp)
                move += alignment.i;
            snprintf(text.data(), text.size(),
                     "(__typeof__(__a))((char *)__a + (%lld))",
                     static_cast<long long>(move));
            return body_call_build(c, text.data(),
                                   common::vspan(bound.data(), 1), t, loc);
        }
    }
    /* counted in an unsigned type, without overflow */
    const char *u = "unsigned long long";
    if (bits > 128)
        u = "__typeof__(__a)";
    else if (bits > 64)
        u = "unsigned __int128";
    else if (pointer)
        u = "__typeof__(sizeof 0)";
    else if (bits <= 32)
        u = "unsigned";
    const char *form =
        "(__typeof__(__a))(((%s)__a + ((%s)__b - 1)) & ~((%s)__b "
        "- 1))";
    if (b->id == BuiltinId::IsAligned)
        form = "((%s)__a & ((%s)__b - (%s)1)) == 0";
    else if (pointer && b->id == BuiltinId::AlignUp)
        form =
            "(__typeof__(__a))((char *)__a + (-(%s)__a & ((%s)__b - (%s)1)))";
    else if (pointer)
        form = "(__typeof__(__a))((char *)__a - ((%s)__a & ((%s)__b - (%s)1)))";
    else if (b->id == BuiltinId::AlignDown)
        form = "(__typeof__(__a))((%s)__a & ~((%s)__b - (%s)1))";
    snprintf(text.data(), text.size(), form, u, u, u);
    AstQualifiedType result = t;
    if (b->id == BuiltinId::IsAligned)
        result = type_basic(AstTypeKind::Bool);
    return body_call_build(c, text.data(), common::vspan(bound.data(), 2),
                           result, loc);
}

using ObjectBits = common::Owned<common::vector<uint8_t>>;

/* the bits of an object of type t at byte `base` that hold its value */
static void object_bits_mark(Context *c, AstQualifiedType t, uint64_t base,
                             ObjectBits &bits)
{
    if (type_is_array(c, t)) {
        const AstQualifiedType element = type_at(c, t)->base;
        for (uint64_t i = 0; i < type_array_length(c, t); i++)
            object_bits_mark(c, element, base + i * type_size(c, element),
                             bits);
        return;
    }
    if (type_is_record(c, t)) {
        const Tag &tag = c->types.tags[type_at(c, t)->aux];
        for (const Field &field : common::vspan(tag.f, tag.nfield)) {
            if (!field.bitfield) {
                object_bits_mark(c, field.ty, base + field.off / 8, bits);
                continue;
            }
            if (!field.name) /* (an unnamed bit-field is padding) */
                continue;
            const uint64_t first = base * 8 + field.off;
            for (uint64_t i = first; i < first + field.width; i++)
                bits[i / 8] = static_cast<uint8_t>(bits[i / 8] | 1U << (i % 8));
        }
        return;
    }
    if (type_is_complex(c, t)) {
        const AstQualifiedType part = type_at(c, t)->base;
        object_bits_mark(c, part, base, bits);
        object_bits_mark(c, part, base + type_size(c, part), bits);
        return;
    }
    if (type_is_vector(c, t) && !type_is_bool_vector(c, t)) {
        const AstQualifiedType lane = type_at(c, t)->base;
        for (uint32_t i = 0; i < vector_lanes(c, t); i++)
            object_bits_mark(c, lane, base + i * type_size(c, lane), bits);
        return;
    }
    /* (a _BitInt of at most 64 bits is an integer type with a width) */
    if (type_is_integer(c, t) || type_is_vector(c, t)) {
        uint32_t width = 0;
        if (type_is_vector(c, t))
            width = vector_lanes(c, t);
        else
            width = type_integer_bits(c, t);
        for (uint64_t i = base * 8; i < base * 8 + width; i++)
            bits[i / 8] = static_cast<uint8_t>(bits[i / 8] | 1U << (i % 8));
        return;
    }
    uint64_t size = type_size(c, t);
    /* (x87's: ten bytes of its sixteen) */
    if (type_kind(c, t) == AstTypeKind::LongDouble && target_is_x86_64(c) &&
        size == 16)
        size = 10;
    for (uint64_t i = 0; i < size; i++)
        bits[base + i] = 0xff;
}

/* `p` points to an object __builtin_clear_padding takes */
static bool clear_padding_check(Context *c, AstQualifiedType p, uint32_t at)
{
    if (!type_is_pointer(c, p)) {
        report_error(c, at,
                     "passing '%s' to parameter of incompatible type pointer: "
                     "type mismatch at 1st parameter ('%s' vs pointer)",
                     tyname(c, p), tyname(c, p));
        return false;
    }
    const AstQualifiedType object = type_at(c, p)->base;
    if (type_is_function(c, object)) {
        report_error(c, at,
                     "argument to __builtin_clear_padding must be a pointer to "
                     "a trivially-copyable type ('%s' invalid)",
                     tyname(c, p));
        return false;
    }
    if (!type_complete(c, object)) {
        report_error(c, at, "variable has incomplete type '%s'",
                     tyname(c, object));
        report_forward_note(c, object);
        return false;
    }
    if (ast_type_qualifiers(object) & AstQualifierConst) {
        report_error(c, at, "read-only variable is not assignable");
        return false;
    }
    if (type_is_record(c, object)) {
        const Tag &tag = c->types.tags[type_at(c, object)->aux];
        if (tag.nfield) {
            const AstQualifiedType last = tag.f[tag.nfield - 1].ty;
            if (type_is_array(c, last) && !type_complete(c, last)) {
                report_error(c, at,
                             "'%s' has flexible array member, which is "
                             "unsupported by __builtin_clear_padding",
                             tyname(c, object));
                return false;
            }
        }
    }
    return true;
}

static uint32_t clear_padding_build(Context *c, uint32_t pointer, uint32_t loc)
{
    const AstQualifiedType object = type_at(c, node_at(c, pointer)->ty)->base;
    ObjectBits bits;
    bits.resize(static_cast<size_t>(type_size(c, object)));
    object_bits_mark(c, object, 0, bits);
    const char *qualifier = "";
    if (ast_type_qualifiers(object) & AstQualifierVolatile)
        qualifier = "volatile ";
    common::OwnedBuffer text;
    common::print(text.get(), "({ ", qualifier, "unsigned char *__p = (",
                  qualifier, "unsigned char *)__a; (void)__p; ");
    for (size_t i = 0; i < bits.size(); i++) {
        if (!bits[i])
            common::print(text.get(), "__p[", i, "] = 0; ");
        else if (bits[i] != 0xff)
            common::print(text.get(), "__p[", i, "] &= ", unsigned{bits[i]},
                          "; ");
    }
    common::buffer_string_append(text.get(), "})");
    const BodyArgument bound = {
        .name = "__a", .value = pointer, .is_operand = false};
    return body_call_build(c, text.data(), common::vspan(&bound, 1),
                           type_basic(AstTypeKind::Void), loc);
}

/* __builtin_launder(p), which is p here, __builtin_clear_padding(p), and the
   addresses __builtin_addressof(x) and __builtin_function_start(f) */
uint32_t builtin_object_pointer_build(Context *c, const Builtin *b,
                                      uint32_t loc)
{
    IdList args;
    builtin_arguments_parse(c, &args);
    if (args.size() != 1) {
        builtin_arity_check(c, loc, 1, &args);
        return node_error_new(c, loc);
    }
    if (node_is_error(c, args[0]))
        return args[0];
    /* (clang's __builtin_clear_padding takes no array for its address) */
    const uint32_t at = node_range(c, args[0]).b;
    if (b->id == BuiltinId::AddressOf)
        return address_of_build(c, args[0], loc);
    if (b->id == BuiltinId::FunctionStart) {
        uint32_t f = args[0];
        while (node_at(c, f)->op == AstNodeKind::Address ||
               node_at(c, f)->op == AstNodeKind::Cast)
            f = node_at(c, f)->a;
        if (!type_is_function(c, node_at(c, f)->ty)) {
            report_error(c, loc, "argument must be a function");
            return node_error_new(c, loc);
        }
        return conversion_apply(c, address_of_build(c, f, loc),
                                type_pointer(c, type_basic(AstTypeKind::Void)));
    }
    if (b->id == BuiltinId::ClearPadding) {
        if (!clear_padding_check(c, node_at(c, args[0])->ty, at))
            return node_error_new(c, loc);
        return clear_padding_build(c, conversion_decay(c, args[0]), loc);
    }
    const uint32_t pointer = conversion_decay(c, args[0]);
    const AstQualifiedType p = ast_type_unqualified(node_at(c, pointer)->ty);
    const char *refused = {};
    if (!type_is_pointer(c, p))
        refused = "non-pointer";
    else if (type_kind(c, type_at(c, p)->base) == AstTypeKind::Void)
        refused = "void pointer";
    else if (type_is_function(c, type_at(c, p)->base))
        refused = "function pointer";
    if (refused) {
        report_error(c, loc,
                     "%s argument to '__builtin_launder' is not allowed",
                     refused);
        return node_error_new(c, loc);
    }
    const AstQualifiedType object = type_at(c, p)->base;
    if (!type_complete(c, object)) {
        report_error(c, loc,
                     "incomplete type '%s' where a complete type is required",
                     tyname(c, object));
        report_forward_note(c, object);
        return node_error_new(c, loc);
    }
    return conversion_apply(c, pointer, p);
}

/* __builtin_alloca_with_align(size, alignment in bits): the stack pointer is
   a multiple of 16 bytes, more is rounded up in a block that much larger */
uint32_t builtin_alloca_aligned_build(Context *c, const Builtin *b,
                                      const uint32_t *args, uint32_t loc)
{
    Value alignment{};
    (void)constant_eval(c, args[1], &alignment);
    const auto bytes = static_cast<unsigned long long>(alignment.i) / 8;
    const char *plain = "__builtin_alloca";
    if (b->id == BuiltinId::AllocaUninitialized)
        plain = "__builtin_alloca_uninitialized";
    std::array<char, 160> text;
    if (bytes <= 16)
        snprintf(text.data(), text.size(), "%s(__a)", plain);
    else
        snprintf(text.data(), text.size(),
                 "__builtin_align_up((char *)%s(__a + %llu), %llu)", plain,
                 bytes - 16, bytes);
    const BodyArgument size = {
        .name = "__a", .value = args[0], .is_operand = false};
    return body_call_build(c, text.data(), common::vspan(&size, 1),
                           type_pointer(c, type_basic(AstTypeKind::Void)), loc);
}

} // namespace cc

} // extern "C++"
