/*
 * type-claims.h: -fcxx-dump=type-claims (doc/PLAN-cxx-sema.md, C4): for every
 * expression analysis gave a type, that type and value category, in the
 * encoding of the declarator claims (declarator-claims.h), which
 * src/scripts/cxx-parse.py's PRELUDE defines:
 *
 *     ::vcc_claim::pointer_to<::vcc_claim::const_<int>>
 *
 * vtest's cxx-sema suite compares it with clang's canonical type and value
 * category of the expression at the same place (recorded by
 * src/scripts/cxx-sema-snapshot.py), where [dcl.type.decltype]/1 makes
 * decltype((E)) the type T of E for a prvalue, T& for an lvalue and T&& for an
 * xvalue: the claim says both.
 *
 * A line per expression:
 *
 *     FILE <tab> LINE:COLUMN <tab> LINE:COLUMN-LINE:COLUMN <tab> EXPRESSION
 *          <tab> CLAIM [<tab> VALUE]
 *
 * with the first LINE:COLUMN just after the declaration, as
 * -fcxx-dump=expression-claims writes it, the second the expression's first
 * token and the end of its last (what keys clang's record), and from C++11 on
 * the value of a constant prvalue of integral, float or double type (an
 * integer literal, or a hexadecimal floating literal), which the suite
 * compares with the value clang evaluates.
 *
 * The encoding is checked by -fcxx-dump=selftest.  Included by
 * analysis.cpp inside namespace cplusplus.
 */

#include "frontend/cplusplus/print.h"

#ifndef VCC_CPLUSPLUS_DUMP_TYPE_CLAIMS_H
#define VCC_CPLUSPLUS_DUMP_TYPE_CLAIMS_H

/*
 * Appends the encoding of type t to out; false (and out unchanged) when
 * the type has no encoding yet: a class or an enumeration (its name needs
 * the scope it is declared in, S1), a bit-precise integer (its width is in
 * the token, not the type).
 */
static bool write_type_claim(const Types &table, QualifiedType t,
                             common::Buffer *out);

static bool write_type_claim_unqualified(const Types &table, TypeIndex t,
                                         common::Buffer *out)
{
    const Type &record = table[t];
    switch (record.kind) {
    case Type::Kind::Fundamental:
        if (record.fundamental == FundamentalType::BitPreciseInt ||
            record.fundamental == FundamentalType::UnsignedBitPreciseInt ||
            record.fundamental == FundamentalType::None)
            return false;
        common::buffer_string_append(out,
                                     fundamental_type_name(record.fundamental));
        return true;
    case Type::Kind::Pointer:
        common::buffer_string_append(out, "::vcc_claim::pointer_to<");
        break;
    case Type::Kind::LvalueReference:
        common::buffer_string_append(out, "::vcc_claim::lvalue_reference_to<");
        break;
    case Type::Kind::RvalueReference:
        common::buffer_string_append(out, "::vcc_claim::rvalue_reference_to<");
        break;
    case Type::Kind::Array:
        /* [ext:clang_vla] a run-time bound is no claim clang can check */
        if (record.variable_bound)
            return false;
        if (record.bound_known)
            common::buffer_string_append(out, "::vcc_claim::array_of<");
        else
            common::buffer_string_append(
                out, "::vcc_claim::array_of_unknown_bound<");
        break;
    case Type::Kind::Function:
        common::buffer_string_append(out, "::vcc_claim::function<");
        break;
    case Type::Kind::None:
    case Type::Kind::ClassType:
    case Type::Kind::Enumeration:
    case Type::Kind::PointerToMember:
    case Type::Kind::TemplateParameter:
    case Type::Kind::Dependent:
    case Type::Kind::Placeholder:
    case Type::Kind::PackExpansion:
    case Type::Kind::Atomic:
    case Type::Kind::Complex:
    case Type::Kind::BlockPointer:
    case Type::Kind::BitInt:
    case Type::Kind::ExtVector:
    case Type::Kind::Vector:
    case Type::Kind::Matrix:
        return false;
    }
    if (!write_type_claim(table, record.operand, out))
        return false;
    if (record.kind == Type::Kind::Array && record.bound_known)
        print(out, ", (", static_cast<unsigned long long>(record.bound), ")");
    if (record.kind == Type::Kind::Function) {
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
        if (record.function_ref == RefQualifier::Lvalue)
            common::buffer_string_append(out, " &");
        if (record.function_ref == RefQualifier::Rvalue)
            common::buffer_string_append(out, " &&");
        if (record.non_throwing)
            common::buffer_string_append(out, " noexcept");
    }
    common::buffer_string_append(out, ">");
    return true;
}

static bool write_type_claim(const Types &table, QualifiedType t,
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
    /* (clang's claims have no __unaligned to name) */
    if (t.cv().has(cv_unaligned)) {
        out->n = size;
        return false;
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
static bool write_expression_claim(const Types &table, QualifiedType t,
                                   ValueCategory c, common::Buffer *out)
{
    size_t size = out->n;
    if (c == ValueCategory::Lvalue)
        common::buffer_string_append(out, "::vcc_claim::lvalue_reference_to<");
    else if (c == ValueCategory::Xvalue)
        common::buffer_string_append(out, "::vcc_claim::rvalue_reference_to<");
    if (!write_type_claim(table, t, out)) {
        out->n = size;
        return false;
    }
    if (c != ValueCategory::Prvalue)
        common::buffer_string_append(out, ">");
    return true;
}

#endif
