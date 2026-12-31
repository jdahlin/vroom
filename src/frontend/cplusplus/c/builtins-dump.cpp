/* vcc front end: __builtin_dump_struct(p, print, ...): the calls of the printing function, a line a member, as clang's (C++'s is sema's dump-struct.cpp) */
module;

#include <stdint.h>
#include <string_view>
#include "common/buffer.h"
#include "common/owned-array.h"
#include "common/print.h"
#include "common/span.h"
#include "common/vector.h"

module cc;

import :internal;

extern "C++" {

namespace cc
{

/* the conversion specification printf takes a value of the type with, a lane
   of a vector's when `lane`; "" when there is none */
static const char *dump_number_format(AstTypeKind kind, bool lane)
{
    switch (kind) {
    case AstTypeKind::Bool:
        return lane ? "" : "d";
    case AstTypeKind::Char:
    case AstTypeKind::SignedChar:
        return "hhd";
    case AstTypeKind::UnsignedChar:
        return "hhu";
    case AstTypeKind::Short:
        return "hd";
    case AstTypeKind::UnsignedShort:
        return "hu";
    case AstTypeKind::Int:
        return lane ? "hld" : "d";
    case AstTypeKind::UnsignedInt:
        return lane ? "hlu" : "u";
    case AstTypeKind::Long:
        return "ld";
    case AstTypeKind::UnsignedLong:
        return "lu";
    case AstTypeKind::LongLong:
        return "lld";
    case AstTypeKind::UnsignedLongLong:
        return "llu";
    case AstTypeKind::Float:
        return lane ? "hlf" : "f";
    case AstTypeKind::Double:
        return lane ? "lf" : "f";
    case AstTypeKind::LongDouble:
        return "Lf";
    default:
        return "";
    }
}

static bool is_character(AstTypeKind kind)
{
    return kind == AstTypeKind::Char || kind == AstTypeKind::SignedChar ||
           kind == AstTypeKind::UnsignedChar;
}

/* appends, inside a string literal, how a value of type t is printed; false:
   nothing prints it, its address is */
static bool dump_format_append(Context *c, common::Buffer *out,
                               AstQualifiedType t)
{
    if (type_is_pointer(c, t)) {
        const bool text = is_character(type_kind(c, type_at(c, t)->base));
        common::print(out, text ? R"(\"%.32s\")" : "%p");
        return true;
    }
    const Ctype &type = *type_at(c, t);
    const char *format = "";
    if (type_is_vector(c, t)) {
        format = dump_number_format(type_kind(c, type.base), true);
    } else if (type.kind == AstTypeKind::Enum) {
        const AstTypeKind of = type_kind(c, type.base);
        if (is_character(of))
            format = "c";
        else if (of != AstTypeKind::Bool)
            format = dump_number_format(of, false);
    } else if (!type.n) { /* (not a _BitInt) */
        format = dump_number_format(type.kind, false);
    }
    if (!*format)
        return false;
    common::print(out, "%");
    if (type_is_vector(c, t))
        common::print(out, "v", type_size(c, t) / type_size(c, type.base));
    common::print(out, format);
    return true;
}

/* one call's text: the printing function, the arguments before the format */
struct StructDump {
    Context *c;
    common::Buffer *out;
    const char *called; /* "__f(__c0, " */
};

/* a type's name as a string literal; an unnamed one without its place */
static void dump_type_name(const StructDump &to, AstQualifiedType t)
{
    Context *c = to.c;
    AstQualifiedType element = t;
    while (type_is_array(c, element))
        element = type_at(c, element)->base;
    const Ctype &type = *type_at(c, element);
    if ((type_is_record(c, element) && !type_is_complex(c, element)) ||
        type.kind == AstTypeKind::Enum) {
        const Tag &tag = c->types.tags[type.aux];
        if (!tag.name && !tag.typedef_name) {
            const char *key = "struct";
            if (type.kind == AstTypeKind::Enum)
                key = "enum";
            else if (tag.flags & AstRecordFlagUnion)
                key = "union";
            common::print(to.out, "\"", key, " (unnamed)");
            for (; type_is_array(c, t); t = type_at(c, t)->base)
                common::print(to.out, "[", type_array_length(c, t), "]");
            common::print(to.out, "\"");
            return;
        }
    }
    common::OwnedBuffer spelled;
    bool ok = true;
    type_spell(c, t, "", spelled.get(), &ok);
    std::string_view name(spelled.data(), spelled.size());
    /* (what a diagnostic adds to a vector's name) */
    if (const size_t end = name.find('\x01'); end != name.npos)
        name.remove_suffix(name.size() - end);
    common::print(to.out, "\"", name, "\"");
}

static void dump_indentation(const StructDump &to, uint32_t depth)
{
    common::print(to.out, "\"");
    for (uint32_t i = 0; i < depth; i++)
        common::print(to.out, "  ");
    common::print(to.out, "\"");
}

static void dump_record(const StructDump &to, AstQualifiedType t,
                        std::string_view object, uint32_t depth);

static void dump_members(const StructDump &to, AstQualifiedType t,
                         std::string_view object, uint32_t depth)
{
    Context *c = to.c;
    const Tag &tag = c->types.tags[type_at(c, t)->aux];
    for (const Field &field : common::vspan(tag.f, tag.nfield)) {
        if (!field.name) {
            /* (an anonymous structure's members are this one's) */
            if (type_is_record(c, field.ty))
                dump_members(to, field.ty, object, depth);
            continue;
        }
        const std::string_view name = identifier_text(field.name);
        common::print(to.out, to.called, "\"%s%s %s");
        if (field.bitfield)
            common::print(to.out, " : %zu");
        const bool aggregate =
            type_is_record(c, field.ty) && !type_is_complex(c, field.ty);
        common::print(to.out, " =");
        bool printed = true;
        if (!aggregate) {
            common::print(to.out, " ");
            printed = dump_format_append(c, to.out, field.ty);
            if (!printed)
                common::print(to.out, "*%p");
            common::print(to.out, "\\n");
        }
        common::print(to.out, "\", ");
        dump_indentation(to, depth);
        common::print(to.out, ", ");
        dump_type_name(to, field.ty);
        common::print(to.out, ", \"", name, "\"");
        if (field.bitfield)
            common::print(to.out, ", (__typeof__(sizeof(0)))",
                          unsigned{field.width});
        if (!aggregate)
            common::print(to.out, ", ", printed ? "" : "&", object, ".", name);
        common::print(to.out, "); ");
        if (!aggregate)
            continue;
        common::OwnedBuffer member;
        common::print(member.get(), object, ".", name);
        dump_record(to, field.ty, {member.data(), member.size()}, depth);
    }
}

static void dump_record(const StructDump &to, AstQualifiedType t,
                        std::string_view object, uint32_t depth)
{
    common::print(to.out, to.called, R"x(" {\n"); )x");
    dump_members(to, t, object, depth + 1);
    if (!depth) {
        common::print(to.out, to.called, R"x("}\n"); )x");
        return;
    }
    common::print(to.out, to.called, R"("%s}\n", )");
    dump_indentation(to, depth);
    common::print(to.out, "); ");
}

/* the record argument 0 points to; 0: an error was reported */
static AstQualifiedType dump_arguments_check(Context *c, const IdList &args)
{
    const AstQualifiedType p = node_at(c, args[0])->ty;
    const uint32_t at = node_range(c, args[0]).b;
    if (!type_is_pointer(c, p) || !type_is_record(c, type_at(c, p)->base)) {
        report_error(c, at,
                     "expected pointer to struct as 1st argument to "
                     "'__builtin_dump_struct', found '%s'",
                     tyname(c, p));
        return 0;
    }
    const AstQualifiedType record = type_at(c, p)->base;
    if (!type_complete(c, record)) {
        report_error(c, at,
                     "incomplete type '%s' where a complete type is required",
                     tyname(c, record));
        report_forward_note(c, record);
        return 0;
    }
    const AstQualifiedType f = node_at(c, args[1])->ty;
    if (!type_is_pointer(c, f) || !type_is_function(c, type_at(c, f)->base)) {
        report_error(c, node_range(c, args[1]).b,
                     "expected a callable expression as 2nd argument to "
                     "'__builtin_dump_struct', found '%s'",
                     tyname(c, f));
        return 0;
    }
    return record;
}

uint32_t builtin_dump_struct_build(Context *c, uint32_t loc)
{
    IdList args;
    builtin_arguments_parse(c, &args);
    if (args.size() < 2) {
        builtin_arity_check(c, loc, 2, &args);
        return node_error_new(c, loc);
    }
    for (uint32_t &arg : args) {
        arg = conversion_decay(c, arg);
        if (node_is_error(c, arg))
            return arg;
    }
    const AstQualifiedType record = dump_arguments_check(c, args);
    if (!record)
        return node_error_new(c, loc);
    common::Owned<common::vector<BodyArgument>> bound;
    bound.push_back({.name = "__p", .value = args[0], .is_operand = false});
    bound.push_back({.name = "__f", .value = args[1], .is_operand = false});
    common::OwnedBuffer called;
    common::print(called.get(), "__f(");
    for (uint32_t i = 2; i < args.size(); i++) {
        common::OwnedBuffer name;
        common::print(name.get(), "__c", i);
        common::buffer_append(name.get(), "\0", 1);
        const uint32_t id = port::intern_cstr(name.data());
        common::print(called.get(), identifier_text(id), ", ");
        bound.push_back({.name = identifier_string(id),
                         .value = args[i],
                         .is_operand = false});
    }
    common::buffer_append(called.get(), "\0", 1);
    common::OwnedBuffer text;
    const StructDump to = {.c = c, .out = text.get(), .called = called.data()};
    common::print(text.get(), "({ ", to.called, "\"%s\", ");
    dump_type_name(to, ast_type_unqualified(record));
    common::print(text.get(), "); ");
    /* one error for a function that does not take what the first call has */
    const Ctype &f = *type_at(c, type_at(c, node_at(c, args[1])->ty)->base);
    const bool takes = f.n <= args.size() &&
                       (f.n == args.size() || (f.flags & AstTypeFlagVariadic));
    if (takes)
        dump_record(to, record, "(*__p)", 0);
    common::print(text.get(), "(void)0; })");
    common::buffer_append(text.get(), "\0", 1);
    const uint32_t made = body_call_build(
        c, text.data(), common::vspan(bound.data(), bound.size()),
        type_basic(AstTypeKind::Void), loc);
    if (!takes)
        report(c, "note", loc, {}, {},
               "in call to printing function while dumping struct");
    return made;
}

} // namespace cc

} // extern "C++"
