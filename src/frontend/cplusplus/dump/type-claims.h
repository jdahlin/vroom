/*
 * type-claims.h: -fcxx-dump=type-claims (doc/PLAN-cxx-sema.md, C4): for every
 * expression analysis gave a type, that type and value category, in the
 * encoding of the declarator claims (declarator-claims.h), which
 * bench/cxx-parse.py's PRELUDE defines:
 *
 *     ::vcc_claim::pointer_to<::vcc_claim::const_<int>>
 *
 * bench/cxx-sema.py has clang compile, just after the expression's
 * declaration,
 *
 *     static_assert(__is_same(decltype((E)), CLAIM));
 *
 * where [dcl.type.decltype]/1 makes decltype((E)) the type T of E for a
 * prvalue, T& for an lvalue and T&& for an xvalue: the claim says both.
 *
 * A line per expression:
 *
 *     FILE <tab> LINE:COLUMN <tab> EXPRESSION <tab> CLAIM [<tab> VALUE]
 *
 * with LINE:COLUMN just after the declaration, as
 * -fcxx-dump=expression-claims writes it, and from C++11 on the value of a constant
 * prvalue of integral, float or double type (an integer literal, or a
 * hexadecimal floating literal), which bench/cxx-sema.py checks as
 *
 *     static_assert((E) == VALUE);
 *
 * The encoding is checked by -fcxx-dump=selftest.  Included by
 * analysis.cpp inside namespace cplusplus.
 */
#ifndef VCC_CPLUSPLUS_DUMP_TYPE_CLAIMS_H
#define VCC_CPLUSPLUS_DUMP_TYPE_CLAIMS_H

/*
 * Appends the encoding of type t to out; false (and out unchanged) when
 * the type has no encoding yet: a class or an enumeration (its name needs
 * the scope it is declared in, S1), a bit-precise integer (its width is in
 * the token, not the type).
 */
static bool write_type_claim(const types &table, qualified_type t,
                             common::Buffer *out);

static bool write_type_claim_unqualified(const types &table, type_index t,
                                         common::Buffer *out)
{
    const type &record = table[t];
    switch (record.kind) {
    case type::Kind::fundamental:
        if (record.fundamental == fundamental_type::bit_precise_int ||
            record.fundamental == fundamental_type::unsigned_bit_precise_int ||
            record.fundamental == fundamental_type::none)
            return false;
        common::buffer_string_append(out,
                                     fundamental_type_name(record.fundamental));
        return true;
    case type::Kind::pointer:
        common::buffer_string_append(out, "::vcc_claim::pointer_to<");
        break;
    case type::Kind::lvalue_reference:
        common::buffer_string_append(out, "::vcc_claim::lvalue_reference_to<");
        break;
    case type::Kind::rvalue_reference:
        common::buffer_string_append(out, "::vcc_claim::rvalue_reference_to<");
        break;
    case type::Kind::array:
        /* [ext:clang_vla] a run-time bound is no claim clang can check */
        if (record.variable_bound)
            return false;
        if (record.bound_known)
            common::buffer_string_append(out, "::vcc_claim::array_of<");
        else
            common::buffer_string_append(
                out, "::vcc_claim::array_of_unknown_bound<");
        break;
    case type::Kind::function:
        common::buffer_string_append(out, "::vcc_claim::function<");
        break;
    case type::Kind::none:
    case type::Kind::class_type:
    case type::Kind::enumeration:
    case type::Kind::pointer_to_member:
    case type::Kind::template_parameter:
    case type::Kind::dependent:
    case type::Kind::placeholder:
    case type::Kind::pack_expansion:
    case type::Kind::atomic:
    case type::Kind::complex:
    case type::Kind::block_pointer:
    case type::Kind::bit_int:
    case type::Kind::ext_vector:
    case type::Kind::vector:
        return false;
    }
    if (!write_type_claim(table, record.operand, out))
        return false;
    if (record.kind == type::Kind::array && record.bound_known)
        common::buffer_format_append(
            out, ", (%llu)", static_cast<unsigned long long>(record.bound));
    if (record.kind == type::Kind::function) {
        common::buffer_string_append(out, "(");
        for (uint32_t i = 0; i < record.parameter_count; i++) {
            if (i)
                common::buffer_string_append(out, ", ");
            if (!write_type_claim(table, table.parameters(t)[i], out))
                return false;
        }
        if (record.variadic && record.parameter_count)
            common::buffer_string_append(out, ", ...");
        else if (record.variadic)
            common::buffer_string_append(out, "...");
        common::buffer_string_append(out, ")");
        if (record.function_cv.has(cv_const))
            common::buffer_string_append(out, " const");
        if (record.function_cv.has(cv_volatile))
            common::buffer_string_append(out, " volatile");
        if (record.function_ref == RefQualifier::lvalue)
            common::buffer_string_append(out, " &");
        if (record.function_ref == RefQualifier::rvalue)
            common::buffer_string_append(out, " &&");
        if (record.non_throwing)
            common::buffer_string_append(out, " noexcept");
    }
    common::buffer_string_append(out, ">");
    return true;
}

static bool write_type_claim(const types &table, qualified_type t,
                             common::Buffer *out)
{
    size_t size = out->n;
    unsigned wrappers = 0;
    if (t.cv().has(cv_const)) {
        common::buffer_string_append(out, "::vcc_claim::const_<");
        wrappers++;
    }
    if (t.cv().has(cv_volatile)) {
        common::buffer_string_append(out, "::vcc_claim::volatile_<");
        wrappers++;
    }
    if (t.cv().has(cv_restrict)) {
        common::buffer_string_append(out, "::vcc_claim::restrict_<");
        wrappers++;
    }
    if (!write_type_claim_unqualified(table, t.unqualified(), out)) {
        out->n = size;
        return false;
    }
    for (unsigned i = 0; i < wrappers; i++)
        common::buffer_string_append(out, ">");
    return true;
}

/* the claim for an expression of type t and category c: what
   decltype((E)) is ([dcl.type.decltype]/1.5) */
static bool write_expression_claim(const types &table, qualified_type t,
                                   value_category c, common::Buffer *out)
{
    size_t size = out->n;
    if (c == value_category::lvalue)
        common::buffer_string_append(out, "::vcc_claim::lvalue_reference_to<");
    else if (c == value_category::xvalue)
        common::buffer_string_append(out, "::vcc_claim::rvalue_reference_to<");
    if (!write_type_claim(table, t, out)) {
        out->n = size;
        return false;
    }
    if (c != value_category::prvalue)
        common::buffer_string_append(out, ">");
    return true;
}

#endif
