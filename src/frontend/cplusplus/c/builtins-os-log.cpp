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
static uint32_t builtin_os_log_argument(cc::Context *c, uint32_t a)
{
    a = cc::node_rvalue(c, cc::conversion_decay(c, a));
    if (cc::type_kind(c, cc::node_at(c, a)->ty) == cc::AstTypeFloat)
        return cc::cast_insert(c, a, cc::type_basic(cc::AstTypeDouble),
                               cc::AstCastFloatToFloat);
    if (cc::type_is_integer(c, cc::node_at(c, a)->ty))
        return cc::conversion_apply(c, a,
                                    cc::type_promote(c, cc::node_at(c, a)->ty));
    return a;
}

uint32_t builtin_os_log_build(cc::Context *c, int id, uint32_t loc)
{
    cc::IdList args;
    cc::builtin_arguments_parse(c, &args);
    unsigned first = 0;
    if (id == cc::CcBuiltinOsLogFormat) {
        first = 1;
    } else {
        first = 0;
    }
    if (args.size() < first + 1) {
        cc::builtin_arity_check(c, loc, first + 1, &args);
        return cc::node_error_new(c, loc);
    }
    uint32_t s = args[first];
    while (cc::node_at(c, s)->op == cc::AstNodeCast)
        s = cc::node_at(c, s)->a;
    if (cc::node_at(c, s)->op != cc::AstNodeString) {
        cc::report_error(c, cc::node_at(c, args[first])->loc,
                         "os_log() format must be a string literal");
        return cc::node_error_new(c, loc);
    }
    const char *f = c->strs[cc::node_at(c, s)->a].s;
    uint32_t *va = args.data() + first + 1;
    unsigned nva = args.size() - first - 1;
    for (auto &entry : common::vspan(va, nva))
        entry = cc::builtin_os_log_argument(c, entry);
    cc::OsLogLayout layout = cc::os_log_layout({f, strlen(f)}, nva);
    if (layout.error) {
        cc::report_error(c, loc, "%s", layout.error);
        return cc::node_error_new(c, loc);
    }
    for (auto &item : common::vspan(layout.items.data(), layout.count))
        if (item.argument >= 0)
            item.size = static_cast<uint8_t>(
                cc::type_size(c, cc::node_at(c, va[item.argument])->ty));
    if (id == cc::CcBuiltinOsLogSize)
        return cc::node_integer_new(c, layout.bytes(), c->t_size, loc);

    /* ({ unsigned char *p = buf; p[0] = summary; ...; *(T *)(p + k) = arg; ...; (void *)p; }) */
    cc::IdList body;
    cc::id_list_init(c, &body);
    cc::AstQualifiedType u8p =
        cc::type_pointer(c, cc::type_basic(cc::AstTypeUnsignedChar));
    uint32_t buf = cc::node_rvalue(c, cc::conversion_decay(c, args[0]));
    if (!cc::type_is_pointer(c, cc::node_at(c, buf)->ty)) {
        cc::report_error(c, cc::node_at(c, args[0])->loc,
                         "os_log() buffer must be a pointer");
        return cc::node_error_new(c, loc);
    }
    uint32_t p = cc::lowering_local_new(
        c, &body, u8p, cc::cast_insert(c, buf, u8p, cc::AstCastNop), loc);
#define CC_BUILTIN_OS_LOG_AT(OFF)                                              \
    cc::dereference_build(                                                     \
        c,                                                                     \
        cc::binary_build(c, lex::LexTokenPlus, cc::node_rvalue(c, p),          \
                         cc::node_integer_new(                                 \
                             c, (OFF), cc::type_basic(cc::AstTypeLong), loc),  \
                         loc),                                                 \
        loc)
#define CC_BUILTIN_OS_LOG_BYTE(OFF, V)                                         \
    cc::lowering_statement_append(                                             \
        c, &body,                                                              \
        cc::assignment_build(                                                  \
            c, 0, CC_BUILTIN_OS_LOG_AT(OFF),                                   \
            cc::node_integer_new(                                              \
                c, (V), cc::type_basic(cc::AstTypeUnsignedChar), loc),         \
            loc),                                                              \
        loc)
    CC_BUILTIN_OS_LOG_BYTE(0, layout.summary());
    CC_BUILTIN_OS_LOG_BYTE(1, layout.count);
    uint64_t off = 2;
    for (const auto &item : common::vspan(layout.items.data(), layout.count)) {
        CC_BUILTIN_OS_LOG_BYTE(off, item.descriptor);
        CC_BUILTIN_OS_LOG_BYTE(off + 1, item.size);
        off += 2;
        if (!item.size)
            continue;
        uint32_t v = 0;
        if (item.argument >= 0) {
            v = va[item.argument];
        } else {
            cc::AstQualifiedType of = cc::type_basic(cc::AstTypeUnsignedInt);
            if (item.size == 8)
                of = cc::type_basic(cc::AstTypeUnsignedLongLong);
            v = cc::node_integer_new(c, static_cast<I128>(item.value), of, loc);
        }
        cc::AstQualifiedType t = cc::node_at(c, v)->ty;
        uint32_t at = cc::binary_build(
            c, lex::LexTokenPlus, cc::node_rvalue(c, p),
            cc::node_integer_new(c, static_cast<I128>(off),
                                 cc::type_basic(cc::AstTypeLong), loc),
            loc);
        uint32_t dst = cc::dereference_build(
            c,
            cc::cast_insert(c, at,
                            cc::type_pointer(c, cc::ast_type_unqualified(t)),
                            cc::AstCastNop),
            loc);
        cc::lowering_statement_append(
            c, &body, cc::assignment_build(c, 0, dst, v, loc), loc);
        off += item.size;
    }
    /* an argument without a conversion is not evaluated (clang) */
#undef CC_BUILTIN_OS_LOG_BYTE
#undef CC_BUILTIN_OS_LOG_AT
    cc::AstQualifiedType vp =
        cc::type_pointer(c, cc::type_basic(cc::AstTypeVoid));
    cc::lowering_statement_append(
        c, &body, cc::cast_insert(c, cc::node_rvalue(c, p), vp, cc::AstCastNop),
        loc);
    uint32_t block = cc::statement_new(
        c, cc::AstNodeBlock, loc, 0, cc::id_list_freeze(c, &body), body.size());
    uint32_t out = cc::node_new(c, cc::AstNodeStatementExpression, vp, loc);
    cc::node_at(c, out)->a = block;
    return out;
}

} // namespace cc

} // extern "C++"
