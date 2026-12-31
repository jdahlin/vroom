/*
 * diagnostics.cpp: the errors analysis reports, as clang prints one.
 */
module;

#include <array>
#include <math.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <string_view>

module cplusplus;

import :internal;
import :context;
import :model;

extern "C++" {

namespace cplusplus::sema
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
    if (hack_me) {
        hack_refused = true;
        if (hack_sema)
            hack_give_up(what);
        return {Failure::Diagnosed};
    }
    notes_dropped = false;
    DiagnosticText message;
    format(message, "vcc does not analyse {} yet [{}]", what, subclause);
    sink.report({.severity = DiagnosticSeverity::Error,
                 .at = source_location(at),
                 .message = message.text()});
    error_count++;
    refusal_count++;
    return record(at, subclause, Failure::Unsupported);
}

Failed Diagnostics::ill_formed(SyntaxElement at, const char *rule,
                               const char *message)
{
    return ill_formed(location(at), rule, message);
}

void Diagnostics::trap(Location at, const char *message)
{
    trapped_count++;
    if (!explained || explained->where || trapping != 1)
        return;
    explained->where = at;
    explained->message.append(message);
}

Failed Diagnostics::ill_formed(Location at, const char *rule,
                               const char *message)
{
    if (hack_me && !(hack_sema && trapping)) {
        hack_refused = true;
        if (hack_sema)
            hack_give_up(message);
        return {Failure::Diagnosed};
    }
    if (trapping) {
        trap(at, message);
        return {Failure::Diagnosed};
    }
    notes_dropped = false;
    DiagnosticText text;
    format(text, "{} [{}]", message, rule);
    sink.report({.severity = DiagnosticSeverity::Error,
                 .at = source_location(at),
                 .message = text.text()});
    error_count++;
    return record(at, rule, Failure::Diagnosed);
}

void Diagnostics::warning(Location at, const char *group, const char *message)
{
    warn(at,
         {.kind = DiagnosticClass::Warning,
          .mapping = DefaultMapping::Warning,
          .group = group},
         message);
}

bool Diagnostics::enables(const char *group) const
{
    DiagnosticNature d = {.kind = DiagnosticClass::Warning,
                          .mapping = DefaultMapping::Ignore,
                          .group = group};
    return severity(d) != DiagnosticSeverity::Ignored;
}

void Diagnostics::optional_warning(Location at, const char *group,
                                   const char *message)
{
    warn(at,
         {.kind = DiagnosticClass::Warning,
          .mapping = DefaultMapping::Ignore,
          .group = group},
         message);
}

void Diagnostics::extension_warning(Location at, const char *group,
                                    const char *message)
{
    warn(at,
         {.kind = DiagnosticClass::ExtensionWarning,
          .mapping = DefaultMapping::Warning,
          .group = group},
         message);
}

void Diagnostics::pedantic_extension(Location at, const char *group,
                                     const char *message)
{
    warn(at,
         {.kind = DiagnosticClass::Extension,
          .mapping = DefaultMapping::Ignore,
          .group = group},
         message);
}

Checked Diagnostics::extension_error(Location at, const char *group,
                                     const char *message)
{
    if (trapping) {
        trap(at, message);
        return Failed{Failure::Diagnosed};
    }
    warn(at,
         {.kind = DiagnosticClass::ExtensionWarning,
          .mapping = DefaultMapping::Error,
          .group = group},
         message);
    return done;
}

/* [impl.clang]: no warning in a system header, whatever its severity, but
   for those clang's DiagnosticSemaKinds.td marks ShowInSystemHeader:
   diagnose_if's here; and none of an imported unit's text, whose own compile
   gave it, but for a specialization made here */
bool Diagnostics::shows_warning(Location at, const char *group) const
{
    if (units && !instantiating &&
        (*units).text_at(number(at)).unit != own_module_unit)
        return false;
    return !in_system_header(at) || !strcmp(group, "user-defined-warnings");
}

/* (one that is an error by the options is no violation: analysis goes on) */
void Diagnostics::warn(Location at, const DiagnosticNature &d,
                       const char *message)
{
    if (hack_me && !hack_sema) {
        hack_refused = true;
        return;
    }
    if (trapping)
        return;
    DiagnosticSeverity severity = DiagnosticSeverity::Ignored;
    if (shows_warning(at, d.group))
        severity = this->severity(d, at);
    notes_dropped = severity == DiagnosticSeverity::Ignored;
    if (!notes_dropped && hack_me)
        hack_give_up(message);
    if (notes_dropped)
        return;
    bool error = severity >= DiagnosticSeverity::Error;
    if (error)
        error_count++;
    sink.report({.severity = severity,
                 .at = source_location(at),
                 .message = message,
                 .group = d.group,
                 .promoted = error && d.mapping != DefaultMapping::Error});
}

void Diagnostics::note(Location at, const char *message)
{
    if (trapping || notes_dropped)
        return;
    sink.report({.severity = DiagnosticSeverity::Note,
                 .at = source_location(at),
                 .message = message});
}

/* the type's cv-qualifiers as clang prints them before a name or after a
   declarator's * ("const", "const volatile") */
static void append_qualifiers(DiagnosticText &out, CvQualifiers cv)
{
    const char *words = cv_spelling(cv);
    out.append(words);
    if (!cv.space)
        return;
    if (*words)
        out.append(" ");
    std::array<char, 48> text{};
    snprintf(text.data(), text.size(), "__attribute__((address_space(%d)))",
             cv.space - 1);
    out.append(text.data());
}

/* a fundamental type's spelling (std::nullptr_t's is the caller's)
   appended: a bit-precise integer's has its width */
static void append_fundamental(DiagnosticText &out, FundamentalType type)
{
    if (!is_bit_int(type)) {
        out.append(fundamental_type_name(type));
        return;
    }
    if (bit_int_is_unsigned(type))
        out.append("unsigned ");
    std::array<char, 16> text{};
    snprintf(text.data(), text.size(), "_BitInt(%u)", bit_int_width(type));
    out.append(text.data());
}

/* clang's type printer: a declarator is built inside out, so `decl` is
   what is around the type's name so far ("*", "(*)[3]"): a pointer or
   reference adds its mark (parenthesized around an array or function),
   an array its bound and a function its parameters after it, and the
   type at the bottom is written before it */
static void spell(const Diagnostics &d, DiagnosticText &out, Type type,
                  const DiagnosticText &decl);

/* [dcl.fct]/1: "const volatile &&", what is written of it */
static void append_object_qualifiers(DiagnosticText &out, FunctionQualifiers of)
{
    out.append(cv_spelling(of.cv));
    if (of.ref == RefQualifier::None)
        return;
    if (of.cv.any())
        out.append(" ");
    if (of.ref == RefQualifier::Rvalue)
        out.append("&&");
    else
        out.append("&");
}

void Diagnostics::append_argument(DiagnosticText &out,
                                  FunctionQualifiers of) const
{
    append_object_qualifiers(out, of);
}

/* clang: a specialization's `i`th template argument, "int", "3" (a
   value-dependent argument as "<expr>") */
static void spell_arguments(const Diagnostics &d, DiagnosticText &out,
                            Specialization s, Optional<bool> pack_typed);

void Diagnostics::append_value(DiagnosticText &out, ConstantValue value,
                               FundamentalType type) const
{
    if (Type::fundamental(type).is_floating_point()) {
        out.append_floating(
            common::softfloat_to_double(binary128_of(value, type)), 6);
        return;
    }
    if (is_big_integer(type)) {
        OwnedBuffer digits;
        big_integer_of(value, type).append_decimal(digits);
        out.append(digits.data(), digits.size());
        return;
    }
    if (!has_two_words(type)) {
        out.append_integer(value.low, is_signed(type));
        return;
    }
    if (is_signed(type))
        out.append_integer(static_cast<common::Int128>(value.bits()), '\0');
    else
        out.append_magnitude(value.bits(), false, '\0');
}

const char *integer_suffix(FundamentalType type)
{
    switch (type) {
    case FundamentalType::UnsignedInt:
        return "U";
    case FundamentalType::LongInt:
        return "L";
    case FundamentalType::UnsignedLongInt:
        return "UL";
    case FundamentalType::LongLongInt:
        return "LL";
    case FundamentalType::UnsignedLongLongInt:
        return "ULL";
    default:
        return "";
    }
}

bool is_character(FundamentalType type)
{
    switch (type) {
    case FundamentalType::Char:
    case FundamentalType::SignedChar:
    case FundamentalType::UnsignedChar:
    case FundamentalType::Char8T:
    case FundamentalType::Char16T:
    case FundamentalType::Char32T:
    case FundamentalType::WcharT:
        return true;
    default:
        return false;
    }
}

void append_character(DiagnosticText &out, uint64_t v, FundamentalType type)
{
    switch (type) {
    case FundamentalType::WcharT:
        out.append("L");
        break;
    case FundamentalType::Char8T:
        out.append("u8");
        break;
    case FundamentalType::Char16T:
        out.append("u");
        break;
    case FundamentalType::Char32T:
        out.append("U");
        break;
    default:
        break;
    }
    /* [lex.ccon] Table 9's simple-escape-sequences ('"' and '?' as they
       are) */
    static constexpr std::string_view escaped = "\\'\a\b\f\n\r\t\v";
    static constexpr std::string_view letters = "\\'abfnrtv";
    std::array<char, 16> text{};
    /* (a negative char's or signed char's bits above its byte) */
    if ((v & 0xffffff00) == 0xffffff00)
        v &= 0xff;
    v &= 0xffffffff;
    size_t escape = std::string_view::npos;
    if (v < 0x80)
        escape = escaped.find(static_cast<char>(v));
    if (escape != std::string_view::npos)
        snprintf(text.data(), text.size(), "'\\%c'", letters[escape]);
    else if (v >= 0x20 && v < 0x7f)
        snprintf(text.data(), text.size(), "'%c'", static_cast<char>(v));
    else if (v <= 0xff)
        snprintf(text.data(), text.size(), "'\\x%02x'",
                 static_cast<unsigned>(v));
    else if (v <= 0xffff)
        snprintf(text.data(), text.size(), "'\\u%04x'",
                 static_cast<unsigned>(v));
    else
        snprintf(text.data(), text.size(), "'\\U%08x'",
                 static_cast<unsigned>(v));
    out.append(text.data());
}

void Diagnostics::append_integral_argument(DiagnosticText &out,
                                           ConstantValue value, Type type,
                                           bool typed) const
{
    FundamentalType which = type.representation();
    if (type.as_enumeration() && debug_names) {
        out.append("(");
        append_type(out, type.unqualified());
        out.append(")");
        append_value(out, value, which);
        return;
    }
    if (auto enumeration = type.as_enumeration()) {
        for (Enumerator e : enumeration->enumerators())
            if (e.value() == value) {
                if (enumeration->is_scoped()) {
                    if (naming)
                        naming->append_scope(out, *enumeration);
                    else
                        append_type(out, type.unqualified());
                    out.append("::");
                    append_name(out, e.name());
                } else if (naming) {
                    naming->append(out, e);
                } else {
                    append_qualified_name(out, e);
                }
                return;
            }
        if (typed) {
            out.append("(");
            append_type(out, type);
            out.append(")");
        }
        append_value(out, value, which);
        return;
    }
    if (which == FundamentalType::Bool) {
        if (value.low)
            out.append("true");
        else
            out.append("false");
        return;
    }
    const char *suffix = integer_suffix(which);
    bool narrow_named = which == FundamentalType::SignedChar ||
                        which == FundamentalType::UnsignedChar;
    bool unsuffixed = !*suffix && which != FundamentalType::Int;
    if (typed && (narrow_named || (unsuffixed && !is_character(which)))) {
        out.append("(");
        append_type(out, type.unqualified());
        out.append(")");
    }
    if (is_character(which)) {
        append_character(out, value.low, which);
        return;
    }
    append_value(out, value, which);
    if (typed)
        out.append(suffix);
}

/* clang: an argument of another type than an integral one: 
   "nullptr", "&x", "&C::m", a reference's "x", an object's type */
static void spell_value(const Diagnostics &d, DiagnosticText &out, Type type,
                        Specialization s, uint32_t i, bool nested)
{
    ConstantValue held = s.argument_value(i);
    /* (clang: of an object's members, the number) */
    if (d.naming && nested && type.representation() != FundamentalType::Bool &&
        (type.is_integral() || type.as_enumeration())) {
        d.append_value(out, held, type.representation());
        return;
    }
    if (type.is_integral() || type.as_enumeration()) {
        d.append_integral_argument(out, held, type, false);
        return;
    }
    if (type.is_floating_point() && d.naming) {
        std::array<char, 32> text{};
        snprintf(text.data(), text.size(), "%e",
                 common::softfloat_to_double(
                     d.binary128_of(held, type.representation())));
        out.append(text.data());
        return;
    }
    if (type.is_floating_point()) {
        d.append_value(out, held, type.representation());
        return;
    }
    uint64_t value = held.low;
    if (value == 0) {
        out.append("nullptr");
        return;
    }
    auto named = s.argument_referent(i);
    if (!named) {
        out.append("<expr>");
        return;
    }
    if (d.naming) {
        d.naming->append_referent(out, type, held, *named, nested);
        return;
    }
    if (type.as_pointer() || type.as_member_pointer())
        out.append("&");
    d.append_qualified_name(out, *named);
}

/* the values of a subobject of type `type` of a template parameter object, its
   list's from the `next`-th on (Variable::parameter_object()) */
static void spell_object(const Diagnostics &d, DiagnosticText &out, Type type,
                         Specialization values, uint32_t &next)
{
    if (!type.as_array() && !type.as_class() && !type.as_vector() &&
        !type.as_complex()) {
        spell_value(d, out, type, values, next++, true);
        return;
    }
    const char *before = "";
    out.append("{");
    if (auto c = type.as_class()) {
        Optional<uint64_t> active;
        if (c->key() == ClassKey::Union)
            active = values.argument(next++).kept();
        for (BaseClass base : c->bases()) {
            out.append(before);
            before = ", ";
            spell_object(d, out, Type::of_class(base.base), values, next);
        }
        uint64_t position = 0;
        for (Declaration declared : c->members()) {
            auto member = declared.as_data_member();
            if (!member)
                continue;
            position++;
            if (active && *active != position)
                continue;
            out.append(before);
            before = ", ";
            if (active) {
                out.append(".");
                d.append_name(out, member->name());
                out.append(" = ");
            }
            spell_object(d, out, member->type(), values, next);
        }
    } else {
        Type element = type;
        uint64_t count = 2;
        if (auto array = type.as_array()) {
            element = array->element();
            count = array->bound();
        } else if (auto vector = type.as_vector()) {
            element = vector->element();
            count = vector->lanes();
        } else {
            element = type.as_complex()->part();
        }
        for (uint64_t i = 0; i < count; i++) {
            out.append(before);
            before = ", ";
            spell_object(d, out, element, values, next);
        }
    }
    out.append("}");
}

static void spell_object_argument(const Diagnostics &d, DiagnosticText &out,
                                  Specialization s, uint32_t i)
{
    Type type = s.argument_type(i);
    spell(d, out, type.unqualified(), DiagnosticText());
    Optional<Variable> object;
    if (auto named = s.argument_referent(i))
        object = named->as_variable();
    bool whole = d.object_arguments_whole || d.naming;
    if (!whole || !object || !object->parameter_object()) {
        out.append("{...}");
        return;
    }
    uint32_t next = 1;
    spell_object(d, out, type, *object->parameter_object(), next);
}

void Diagnostics::append_other_argument(DiagnosticText &out, Specialization s,
                                        uint32_t i) const
{
    Type type = s.argument_type(i);
    if (type.as_class())
        spell_object_argument(*this, out, s, i);
    else
        spell_value(*this, out, type, s, i, false);
}

static void spell_argument(const Diagnostics &d, DiagnosticText &out,
                           Specialization s, uint32_t i, bool typed)
{
    TemplateArgument argument = s.argument(i);
    Type type = s.argument_type(i);
    switch (argument.kind) {
    case TemplateArgumentKind::Type:
        spell(d, out, type, DiagnosticText());
        break;
    case TemplateArgumentKind::Value: {
        if (type.is_integral() || type.as_enumeration()) {
            d.append_integral_argument(out, s.argument_value(i), type, typed);
            break;
        }
        d.append_other_argument(out, s, i);
        break;
    }
    case TemplateArgumentKind::Expression:
        out.append("<expr>");
        break;
    case TemplateArgumentKind::DependentTemplate:
        spell(d, out, s.argument_type(i), DiagnosticText());
        break;
    case TemplateArgumentKind::Template:
        if (d.naming)
            d.naming->append(out, s.argument_template(i));
        else
            d.append_qualified_name(out, s.argument_template(i));
        break;
    /* (its elements among the others, or as one: "<int, char>") */
    case TemplateArgumentKind::Pack:
        spell_arguments(d, out, s.elements(i), typed);
        break;
    }
    if (argument.expansion)
        out.append("...");
}

/* (`pack_typed`: `s` is a pack's elements: whether typed) */
static void spell_list(const Diagnostics &d, DiagnosticText &out,
                       Specialization s, uint32_t count, bool &first,
                       Optional<bool> pack_typed)
{
    for (uint32_t i = 0; i < count; i++) {
        bool typed = pack_typed.value_or(false);
        if (!pack_typed)
            typed = s.typed_argument(i);
        if (s.argument(i).kind == TemplateArgumentKind::Pack) {
            Specialization pack = s.elements(i);
            spell_list(d, out, pack, pack.argument_count(), first, typed);
            continue;
        }
        if (!first)
            out.append(", ");
        first = false;
        spell_argument(d, out, s, i, typed);
    }
}

/* clang: a specialization's template-argument-list, "<int, 3>" */
static void spell_arguments(const Diagnostics &d, DiagnosticText &out,
                            Specialization s, Optional<bool> pack_typed)
{
    /* (in debug information too: each level of A<B<C, C>, B<C, C>> doubles the text) */
    if (out.size() > Diagnostics::name_bound) {
        out.append("<...>");
        return;
    }
    out.append("<");
    bool first = true;
    uint32_t count = s.argument_count();
    if (d.shown && !pack_typed)
        count = d.shown->count(s);
    spell_list(d, out, s, count, first, pack_typed);
    if (d.debug_names && out.text()[out.size() - 1] == '>')
        out.append(" ");
    out.append(">");
}

void Diagnostics::append_typed_class(DiagnosticText &out, Class c) const
{
    append_qualified_name(out, c);
    if (auto made = c.specialization())
        spell_arguments(*this, out, *made, true);
}

void Diagnostics::append_template_argument(DiagnosticText &out,
                                           Specialization s, uint32_t i) const
{
    spell_argument(*this, out, s, i, false);
}

void Diagnostics::append_template_arguments(DiagnosticText &out,
                                            Specialization s) const
{
    spell_arguments(*this, out, s, none_value);
}

void Diagnostics::append_argument(DiagnosticText &out,
                                  TemplateBindings bindings) const
{
    Specialization s = bindings.of;
    Template of = s.of();
    for (uint32_t i = 0; i < s.argument_count(); i++) {
        if (i)
            out.append(", ");
        /* (a list not arranged among the parameters yet) */
        if (i >= of.parameter_count())
            break;
        if (auto name = of.parameter(i).name)
            append_argument(out, *name);
        out.append(" = ");
        spell_argument(*this, out, s, i, s.typed_argument(i));
    }
}

static void spell(const Diagnostics &d, DiagnosticText &out, Type type,
                  const DiagnosticText &decl)
{
    CvQualifiers cv = type.qualifiers();
    /* (its pointer says __ptr32) */
    if (d.has_narrow_pointers() && cv.space == CvQualifiers::narrow)
        cv.space = 0;
    Optional<Type> inner;
    /* clang: "int C::*" */
    DiagnosticText pointer_mark;
    if (auto member = type.as_member_pointer()) {
        inner = member->member_type();
        Type of = member->class_type();
        if (auto class_ = of.as_class(); class_ && d.naming)
            d.naming->append_scope(pointer_mark, *class_);
        else
            spell(d, pointer_mark, of, DiagnosticText());
        pointer_mark.append("::*");
    }
    const char *mark = "*";
    if (auto pointer = type.as_pointer())
        inner = pointer->pointee();
    if (auto block = type.as_block_pointer()) {
        inner = *block;
        mark = "^";
    }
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
        if (pointer_mark.empty())
            next.append(mark);
        next.append(pointer_mark);
        append_qualifiers(next, cv);
        if (type.is_narrow_pointer()) {
            if (cv.any())
                next.append(" ");
            next.append("__ptr32");
        }
        if ((cv.any() || type.is_narrow_pointer()) && !decl.empty())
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
        if (FunctionQualifiers of = function->qualifiers(); of.of_object()) {
            next.append(" ");
            append_object_qualifiers(next, of);
        }
        if (function->is_noexcept())
            next.append(" noexcept");
        if (CallingConvention convention = function->qualifiers().convention;
            convention != CallingConvention::Standard) {
            next.append(" __attribute__((");
            next.append(convention_attribute(convention));
            next.append("))");
        }
        spell(d, out, function->return_type(), next);
        return;
    }
    if (cv.any()) {
        append_qualifiers(out, cv);
        out.append(" ");
    }
    if (auto complex = type.as_complex()) {
        out.append("_Complex ");
        append_fundamental(out, complex->part().fundamental_type());
    } else if (auto atomic = type.as_atomic()) {
        out.append("_Atomic(");
        spell(d, out, atomic->value(), DiagnosticText());
        out.append(")");
    } else if (type.is_dependent_bit_int()) {
        if (type.bit_int_expression_unsigned())
            out.append("unsigned ");
        out.append("_BitInt(<dependent>)");
    } else if (auto column = type.matrix_column()) {
        spell(d, out, column->as_array()->element(), DiagnosticText());
        out.append(" __attribute__((matrix_type(");
        out.append_integer(column->as_array()->bound(), false);
        out.append(", ");
        out.append_integer(type.matrix_columns(), false);
        out.append(")))");
    } else if (auto vector = type.as_vector()) {
        /* clang: "__attribute__((__vector_size__(4 * sizeof(int)))) int",
           "int __attribute__((ext_vector_type(4)))" */
        DiagnosticText element;
        spell(d, element, vector->element(), DiagnosticText());
        if (vector->is_neon()) {
            /* clang: "__attribute__((neon_vector_type(4))) int" */
            out.append("__attribute__((");
            if (vector->kind() == VectorKind::Neon)
                out.append("neon_vector_type(");
            else
                out.append("neon_polyvector_type(");
            out.append_integer(vector->lanes(), false);
            out.append("))) ");
            out.append(element);
        } else if (!vector->is_extended()) {
            out.append("__attribute__((__vector_size__(");
            out.append_integer(vector->lanes(), false);
            out.append(" * sizeof(");
            out.append(element);
            out.append(")))) ");
            out.append(element);
        } else {
            out.append(element);
            out.append(" __attribute__((ext_vector_type(");
            out.append_integer(vector->lanes(), false);
            out.append(")))");
        }
    } else if (auto dependent = type.as_dependent_name()) {
        /* clang: "typename T::type", "enum T::E" */
        switch (dependent->keyword) {
        case ElaboratedKeyword::None:
            out.append("typename ");
            break;
        case ElaboratedKeyword::Class:
            out.append("class ");
            break;
        case ElaboratedKeyword::Union:
            out.append("union ");
            break;
        case ElaboratedKeyword::Enum:
            out.append("enum ");
            break;
        }
        spell(d, out, dependent->qualifier, DiagnosticText());
        out.append("::");
        d.append_name(out, dependent->name);
        if (auto arguments = type.dependent_name_arguments())
            spell_arguments(d, out, *arguments, none_value);
    } else if (auto pattern = type.as_pack_expansion()) {
        spell(d, out, *pattern, DiagnosticText());
        out.append("...");
    } else if (auto indexed = type.as_pack_indexed()) {
        spell(d, out, *indexed, DiagnosticText());
        out.append("...[<index>]");
    } else if (type.as_dependent_decltype()) {
        out.append("decltype(<dependent>)");
    } else if (auto of = type.as_deduced_class()) {
        d.append_qualified_name(out, *of);
    } else if (auto made = type.as_transformation()) {
        out.append(type_transformation_name(made->which));
        out.append("(");
        spell(d, out, made->operand, DiagnosticText());
        out.append(")");
    } else if (auto class_ = type.as_class(); class_ && d.naming) {
        d.naming->append(out, *class_);
    } else if (auto named = type.as_enumeration(); named && d.naming) {
        d.naming->append(out, *named);
    } else if (class_) {
        d.append_qualified_name(out, *class_);
        d.append_class_arguments(out, *class_);
    } else if (auto written = type.dependent_specialization()) {
        d.append_qualified_name(out, written->of());
        spell_arguments(d, out, *written, none_value);
    } else if (auto parameter = type.as_template_parameter()) {
        /* clang's canonical spelling of a template parameter's type */
        out.append("type-parameter-");
        out.append_integer(parameter->depth, false);
        out.append("-");
        out.append_integer(parameter->index, false);
    } else if (auto enumeration = type.as_enumeration()) {
        d.append_qualified_name(out, *enumeration);
    } else if (auto concept_ = type.placeholder_concept()) {
        d.append_qualified_name(out, Declaration(*concept_));
        if (type.is_decltype_auto())
            out.append(" decltype(auto)");
        else
            out.append(" auto");
    } else if (type.is_placeholder()) {
        out.append("auto");
    } else if (type.is_decltype_auto()) {
        out.append("decltype(auto)");
    } else if (type.fundamental_type() == FundamentalType::StdNullptrT) {
        out.append("std::nullptr_t");
    } else {
        append_fundamental(out, type.fundamental_type());
    }
    /* (clang writes an array's bound right after the type: int[3]) */
    if (!decl.empty() && decl.first() != '[')
        out.append(" ");
    out.append(decl);
}

/* [impl.clang]: the owner of `d` as it is named before `d`: an inline
   namespace is left out where the name alone finds the same declarations in
   the namespace around it */
static Optional<Declaration> named_owner(Declaration d)
{
    auto owner = d.scope().owner();
    Name name = d.name();
    while (owner && !(name == Name(0))) {
        auto space = owner->as_namespace();
        if (!space || !space->is_inline() || owner->scope().find(name))
            break;
        owner = owner->scope().owner();
    }
    return owner;
}

void Diagnostics::append_qualified_name(DiagnosticText &out,
                                        Declaration d) const
{
    if (auto owner = named_owner(d)) {
        if (owner->as_namespace() || owner->as_class()) {
            append_qualified_name(out, *owner);
            if (auto c = owner->as_class())
                append_class_arguments(out, *c);
            out.append("::");
        }
    }
    /* clang: an unnamed class or enumeration is "(unnamed struct at
       FILE:LINE:COL)" */
    if (d.name() == Name(0) && d.as_namespace()) {
        out.append("(anonymous namespace)");
        return;
    }
    if (d.name() == Name(0)) {
        append_unnamed(out, d);
        return;
    }
    append_name(out, d.name());
    append_conversion_type(out, d);
}

void Diagnostics::append_argument(DiagnosticText &out, Declaration d) const
{
    append_qualified_name(out, d);
    if (auto c = d.as_class())
        append_class_arguments(out, *c);
}

void Diagnostics::append_class_arguments(DiagnosticText &out, Class c) const
{
    auto made = c.specialization();
    if (!made)
        return;
    DiagnosticText written;
    if (c.explicitly() == Explicitly::Specialized &&
        written_arguments(Declaration(c).where(), written))
        out.append(written);
    else
        append_template_arguments(out, *made);
}

void Diagnostics::append_unnamed(DiagnosticText &out, Declaration d) const
{
    const char *kind = "enum";
    if (auto class_ = d.as_class()) {
        switch (class_->key()) {
        case ClassKey::Class:
            kind = "class";
            break;
        case ClassKey::Struct:
            kind = "struct";
            break;
        case ClassKey::Union:
            kind = "union";
            break;
        }
    }
    SourcePosition p = named_position(d.where());
    /* (a closure type "(lambda at ...)") */
    const char *how = "(unnamed ";
    const char *what = kind;
    if (auto class_ = d.as_class()) {
        if (auto object = class_->anonymous_object();
            object && object->as_data_member())
            how = "(anonymous ";
        if (class_->is_closure()) {
            how = "(";
            what = "lambda";
        }
    }
    out.append(how);
    out.append(what);
    out.append(" at ");
    out.append(p.file_name);
    out.append(":");
    out.append_integer(p.line, false);
    out.append(":");
    out.append_integer(p.column, false);
    out.append(")");
}

void Diagnostics::append_conversion_type(DiagnosticText &out,
                                         Declaration d) const
{
    auto conversion = d.as_function();
    if (!conversion || !d.name().is_conversion())
        return;
    out.append(" ");
    append_type(out, conversion->declared_return_type());
}

void Diagnostics::append_type(DiagnosticText &out, Type type) const
{
    spell(*this, out, type, DiagnosticText());
}

void Diagnostics::append_declaration(DiagnosticText &out, Type type,
                                     const DiagnosticText &declarator) const
{
    spell(*this, out, type, declarator);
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

} // namespace cplusplus::sema

} // extern "C++"
