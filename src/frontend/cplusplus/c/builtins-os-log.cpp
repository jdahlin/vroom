/* vcc front end: __builtin_os_log_format and _buffer_size (Apple's os/trace_base.h); see builtin-table.c for where a builtin's other facts live */
module;

#include <stdint.h>
#include <string.h>

module cc;

import :internal;

extern "C++" {

namespace cc
{

/* an argument after default promotions (its type gives the item size) */
static uint32_t builtin_os_log_argument(Context *c, uint32_t a)
{
    a = node_rvalue(c, conversion_decay(c, a));
    if (type_kind(c, node_at(c, a)->ty) == AstTypeKind::Float)
        return cast_insert(c, a, type_basic(AstTypeKind::Double),
                           AstCastKind::FloatToFloat);
    if (type_is_integer(c, node_at(c, a)->ty))
        return conversion_apply(c, a, type_promote(c, node_at(c, a)->ty));
    return a;
}

/* p + offset, into the buffer p points at */
static uint32_t os_log_address(Context *c, uint32_t p, uint64_t offset,
                               uint32_t loc)
{
    return binary_build(c, lex::LexTokenPlus, node_rvalue(c, p),
                        node_integer_new(c, static_cast<I128>(offset),
                                         type_basic(AstTypeKind::Long), loc),
                        loc);
}

/* p[offset] = value; */
static void os_log_byte_store(Context *c, IdList *body, uint32_t p,
                              uint32_t loc, uint64_t offset, uint32_t value)
{
    const uint32_t byte =
        dereference_build(c, os_log_address(c, p, offset, loc), loc);
    lowering_statement_append(
        c, body,
        assignment_build(c, 0, byte,
                         node_integer_new(c, value,
                                          type_basic(AstTypeKind::UnsignedChar),
                                          loc),
                         loc),
        loc);
}

uint32_t builtin_os_log_build(Context *c, BuiltinId id, uint32_t loc)
{
    IdList args;
    builtin_arguments_parse(c, &args);
    unsigned first = 0;
    if (id == BuiltinId::OsLogFormat) {
        first = 1;
    } else {
        first = 0;
    }
    if (args.size() < first + 1) {
        builtin_arity_check(c, loc, first + 1, &args);
        return node_error_new(c, loc);
    }
    uint32_t s = args[first];
    while (node_at(c, s)->op == AstNodeKind::Cast)
        s = node_at(c, s)->a;
    if (node_at(c, s)->op != AstNodeKind::String) {
        report_error(c, node_at(c, args[first])->loc,
                     "os_log() format must be a string literal");
        return node_error_new(c, loc);
    }
    const char *f = c->strs[node_at(c, s)->a].s;
    uint32_t *va = args.data() + first + 1;
    unsigned nva = args.size() - first - 1;
    for (auto &entry : common::vspan(va, nva))
        entry = builtin_os_log_argument(c, entry);
    OsLogLayout layout = os_log_layout({f, strlen(f)}, nva);
    if (layout.error) {
        report_error(c, loc, "%s", layout.error);
        return node_error_new(c, loc);
    }
    for (auto &item : common::vspan(layout.items.data(), layout.count))
        if (item.argument >= 0)
            item.size = static_cast<uint8_t>(
                type_size(c, node_at(c, va[item.argument])->ty));
    if (id == BuiltinId::OsLogSize)
        return node_integer_new(c, layout.bytes(), c->t_size, loc);

    /* ({ unsigned char *p = buf; p[0] = summary; ...; *(T *)(p + k) = arg; ...; (void *)p; }) */
    IdList body;
    id_list_init(c, &body);
    AstQualifiedType u8p =
        type_pointer(c, type_basic(AstTypeKind::UnsignedChar));
    uint32_t buf = node_rvalue(c, conversion_decay(c, args[0]));
    if (!type_is_pointer(c, node_at(c, buf)->ty)) {
        report_error(c, node_at(c, args[0])->loc,
                     "os_log() buffer must be a pointer");
        return node_error_new(c, loc);
    }
    uint32_t p = lowering_local_new(
        c, &body, u8p, cast_insert(c, buf, u8p, AstCastKind::Nop), loc);
    os_log_byte_store(c, &body, p, loc, 0, layout.summary());
    os_log_byte_store(c, &body, p, loc, 1, layout.count);
    uint64_t off = 2;
    for (const auto &item : common::vspan(layout.items.data(), layout.count)) {
        os_log_byte_store(c, &body, p, loc, off, item.descriptor);
        os_log_byte_store(c, &body, p, loc, off + 1, item.size);
        off += 2;
        if (!item.size)
            continue;
        uint32_t v = 0;
        if (item.argument >= 0) {
            v = va[item.argument];
        } else {
            AstQualifiedType of = type_basic(AstTypeKind::UnsignedInt);
            if (item.size == 8)
                of = type_basic(AstTypeKind::UnsignedLongLong);
            v = node_integer_new(c, static_cast<I128>(item.value), of, loc);
        }
        AstQualifiedType t = node_at(c, v)->ty;
        uint32_t at = os_log_address(c, p, off, loc);
        uint32_t dst = dereference_build(
            c,
            cast_insert(c, at, type_pointer(c, ast_type_unqualified(t)),
                        AstCastKind::Nop),
            loc);
        lowering_statement_append(c, &body, assignment_build(c, 0, dst, v, loc),
                                  loc);
        off += item.size;
    }
    /* an argument without a conversion is not evaluated (clang) */
    AstQualifiedType vp = type_pointer(c, type_basic(AstTypeKind::Void));
    lowering_statement_append(
        c, &body, cast_insert(c, node_rvalue(c, p), vp, AstCastKind::Nop), loc);
    uint32_t block = statement_new(c, AstNodeKind::Block, loc, 0,
                                   id_list_freeze(c, &body), body.size());
    uint32_t out = node_new(c, AstNodeKind::StatementExpression, vp, loc);
    node_at(c, out)->a = block;
    return out;
}

} // namespace cc

} // extern "C++"
