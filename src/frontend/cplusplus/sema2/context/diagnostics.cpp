/*
 * diagnostics.cpp: the errors analysis reports, as clang prints one.
 */
#include "diagnostics.h"

#include "../model/class.h"
#include "../model/enumeration.h"
#include "../model/namespace.h"

#include <array>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>

namespace cplusplus::sema2
{

Failed Diagnostics::not_yet(SyntaxRef at, const char *subclause,
                            const char *what)
{
    return not_yet(location(at), subclause, what);
}

Failed Diagnostics::not_yet(SyntaxElement at, const char *subclause,
                            const char *what)
{
    return not_yet(location(at), subclause, what);
}

Failed Diagnostics::not_yet(Location at, const char *subclause,
                            const char *what)
{
    SourcePosition p = position(at);
    dprintf(errfd, "%s:%u:%u: error: -fsema2 does not analyse %s yet [%s]\n",
            p.file_name, p.line, p.column, what, subclause);
    error_count++;
    return {Failure::Unsupported};
}

Failed Diagnostics::ill_formed(SyntaxElement at, const char *rule,
                               const char *message)
{
    return ill_formed(location(at), rule, message);
}

Failed Diagnostics::ill_formed(Location at, const char *rule,
                               const char *message)
{
    SourcePosition p = position(at);
    dprintf(errfd, "%s:%u:%u: error: %s [%s]\n", p.file_name, p.line, p.column,
            message, rule);
    error_count++;
    return {Failure::Diagnosed};
}

void Diagnostics::warning(Location at, const char *group, const char *message)
{
    SourcePosition p = position(at);
    dprintf(errfd, "%s:%u:%u: warning: %s [-W%s]\n", p.file_name, p.line,
            p.column, message, group);
}

void Diagnostics::note(Location at, const char *message)
{
    SourcePosition p = position(at);
    dprintf(errfd, "%s:%u:%u: note: %s\n", p.file_name, p.line, p.column,
            message);
}

/* the type's cv-qualifiers as clang prints them before a name or after a
   declarator's * ("const", "const volatile") */
static void append_qualifiers(DiagnosticText &out, CvQualifiers cv)
{
    if (cv.const_)
        out.append("const");
    if (cv.const_ && cv.volatile_)
        out.append(" ");
    if (cv.volatile_)
        out.append("volatile");
}

/* a fundamental type's spelling (std::nullptr_t's is the caller's) */
static const char *fundamental_name(FundamentalType type)
{
    static constexpr std::array names = {
// NOLINTNEXTLINE(cppcoreguidelines-macro-usage): the X-macro of the table
#define FUNDAMENTAL_TYPE(name, spelling) spelling,
#include "../../parser/basic/fundamental-types.inc"
#undef FUNDAMENTAL_TYPE
    };
    return names[static_cast<size_t>(type)];
}

/* clang's type printer: a declarator is built inside out, so `decl` is
   what is around the type's name so far ("*", "(*)[3]"): a pointer or
   reference adds its mark (parenthesized around an array or function),
   an array its bound and a function its parameters after it, and the
   type at the bottom is written before it */
static void spell(const Diagnostics &d, DiagnosticText &out, Type type,
                  const DiagnosticText &decl)
{
    CvQualifiers cv = type.qualifiers();
    Optional<Type> inner;
    const char *mark = "*";
    if (auto pointer = type.as_pointer())
        inner = pointer->pointee();
    if (auto reference = type.as_reference()) {
        inner = reference->referred();
        mark = "&&";
        if (reference->is_lvalue())
            mark = "&";
    }
    if (inner) {
        bool wrap = inner->as_array() || inner->as_function_type();
        DiagnosticText next;
        if (wrap)
            next.append("(");
        next.append(mark);
        append_qualifiers(next, cv);
        if (cv.any() && !decl.empty())
            next.append(" ");
        next.append(decl);
        if (wrap)
            next.append(")");
        spell(d, out, *inner, next);
        return;
    }
    if (auto array = type.as_array()) {
        DiagnosticText next;
        next.append(decl);
        next.append("[");
        if (array->has_bound())
            next.append_integer(array->bound(), false);
        next.append("]");
        spell(d, out, array->element(), next);
        return;
    }
    if (auto function = type.as_function_type()) {
        DiagnosticText next;
        next.append(decl);
        next.append("(");
        bool first = true;
        for (Type parameter : function->parameter_types()) {
            if (!first)
                next.append(", ");
            first = false;
            spell(d, next, parameter, DiagnosticText());
        }
        if (function->is_variadic() && !first)
            next.append(", ...");
        else if (function->is_variadic())
            next.append("...");
        next.append(")");
        if (function->is_noexcept())
            next.append(" noexcept");
        spell(d, out, function->return_type(), next);
        return;
    }
    if (cv.any()) {
        append_qualifiers(out, cv);
        out.append(" ");
    }
    if (auto class_ = type.as_class()) {
        d.append_qualified_name(out, *class_);
    } else if (auto enumeration = type.as_enumeration()) {
        d.append_qualified_name(out, *enumeration);
    } else if (type.fundamental_type() == FundamentalType::StdNullptrT) {
        out.append("std::nullptr_t");
    } else {
        out.append(fundamental_name(type.fundamental_type()));
    }
    /* (clang writes an array's bound right after the type: int[3]) */
    if (!decl.empty() && decl.first() != '[')
        out.append(" ");
    out.append(decl);
}

void Diagnostics::append_qualified_name(DiagnosticText &out,
                                        Declaration d) const
{
    if (auto owner = d.scope().owner()) {
        if (owner->as_namespace() || owner->as_class()) {
            append_qualified_name(out, *owner);
            out.append("::");
        }
    }
    size_t length = 0;
    const char *name = spelling(d.name(), &length);
    out.append(name, length);
}

void Diagnostics::append_type(DiagnosticText &out, Type type) const
{
    spell(*this, out, type, DiagnosticText());
}

void DiagnosticText::append_floating(double value, unsigned precision)
{
    if (isnan(value)) {
        append("NaN");
        return;
    }
    if (signbit(value))
        append("-");
    if (isinf(value)) {
        if (!signbit(value))
            append("+");
        append("Inf");
        return;
    }
    if (value == 0) {
        append("0");
        return;
    }
    /* the exact value's leading digits, correctly rounded: "d.ddde+X" */
    std::array<char, 48> printed{};
    snprintf(printed.data(), printed.size(), "%.*e",
             static_cast<int>(precision) - 1, fabs(value));
    std::array<char, 40> digits{};
    unsigned count = 0;
    const char *p = printed.data();
    for (; *p != 'e'; p++)
        if (*p != '.')
            digits[count++] = *p;
    int exponent = atoi(p + 1);
    while (count > 1 && digits[count - 1] == '0')
        count--;
    /* the power of ten of the last digit, and the format: plain digits
       unless that needs more than three zeros of padding (or more digits
       than the precision) */
    int last = exponent - static_cast<int>(count - 1);
    bool scientific = false;
    if (last >= 0)
        scientific =
            last > 3 || count + static_cast<unsigned>(last) > precision;
    else if (exponent < 0)
        scientific = -exponent > 3;
    if (scientific) {
        append(digits.data(), 1);
        append(".");
        if (count == 1)
            append("0");
        else
            append(digits.data() + 1, count - 1);
        append("E");
        if (exponent >= 0)
            append("+");
        append_integer(common::Int128{exponent}, '\0');
        return;
    }
    if (last >= 0) {
        append(digits.data(), count);
        for (int i = 0; i < last; i++)
            append("0");
        return;
    }
    if (exponent < 0) {
        append("0.");
        for (int i = -1; i > exponent; i--)
            append("0");
        append(digits.data(), count);
        return;
    }
    auto whole = static_cast<unsigned>(exponent) + 1;
    append(digits.data(), whole);
    append(".");
    append(digits.data() + whole, count - whole);
}

} // namespace cplusplus::sema2
