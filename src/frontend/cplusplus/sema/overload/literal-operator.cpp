/*
 * literal-operator.cpp: [over.literal] User-defined literals, the literal
 * operators, and the calls [lex.ext] makes of a user-defined-literal.
 *
 * A literal operator's name is operator""X as an identifier number (X its
 * literal suffix identifier), so declaration and lookup are those of any
 * function.  Not analysed: literal operator templates ([over.literal]/5,
 * declarations the parser keeps for P7), a raw literal operator called for
 * a user-defined-integer-literal and a user-defined-floating-point-literal
 * (whose long double value analysis does not compute).
 */
#include "../../cplusplus-internal.h"
#include "frontend/cplusplus/sema.h"
#include "common/softfloat.h"
#include "common/span.h"

namespace cplusplus
{

namespace
{

/* the literal suffix identifier of a spelling that ends in one after its
   last quote, empty if none */
void suffix_after_quote(const OwnedBuffer &spelling, OwnedBuffer &suffix)
{
    size_t i = spelling.size();
    while (i > 0 && spelling.data()[i - 1] != '"' &&
           spelling.data()[i - 1] != '\'')
        i--;
    common::buffer_append(suffix.get(), spelling.data() + i,
                          spelling.size() - i);
}

} // namespace

uint32_t semantic_analysis::literal_operator_name(const char *suffix,
                                                  size_t length)
{
    OwnedBuffer rest;
    common::buffer_string_append(rest.get(), "\"\"");
    common::buffer_append(rest.get(), suffix, length);
    return operator_identifier(rest.data(), rest.size());
}

/*
 * The literal-operator-id of a declarator:
 *
 *     literal-operator-id:
 *         operator string-literal identifier
 *         operator user-defined-string-literal
 */
analysis_result semantic_analysis::literal_operator_id(LiteralOperatorId id,
                                                       DeclaratorMeaning &m)
{
    OwnedBuffer suffix;
    if (id.suffix_identifier().is_identifier()) {
        /* /1: "The string-literal or user-defined-string-literal in a
           literal-operator-id shall have no encoding-prefix and shall
           contain no characters other than the implicit terminating
           '\0'." */
        OwnedBuffer quotes;
        tokens.spelling(id.literal().token(), quotes.get());
        if (quotes.size() != 2)
            return ill_formed(id,
                              "the string-literal in a literal-operator-id "
                              "shall have no encoding-prefix and contain no "
                              "characters",
                              "over.literal");
        tokens.spelling(id.suffix_identifier().token(), suffix.get());
    } else if (id.size() == 2 && id.literal().is_token()) {
        OwnedBuffer spelling;
        tokens.spelling(id.literal().token(), spelling.get());
        suffix_after_quote(spelling, suffix);
    }
    if (!id.size() || !id.operator_keyword().is_token() || !suffix.size())
        return not_supported_because(
            id, "over.literal",
            "a literal operator id without an operator keyword or a suffix");
    /* [usrlit.suffix]/1: suffixes that do not start with an underscore are
       "reserved for future standardization": a program's declaration is
       ill-formed, no diagnostic required, and clang only warns
       (-Wuser-defined-literals); the standard library declares them, so
       they are accepted */
    m.has_id = true;
    m.id = id.operator_keyword().token();
    m.literal_operator = true;
    tokens.name_token(m.id,
                      literal_operator_name(suffix.data(), suffix.size()));
    return analysis_result::WellFormed;
}

analysis_result semantic_analysis::literal_operator_declaration(SyntaxRef n,
                                                                entity_index f)
{
    const entity &x = entity_table[f];
    /* [over.literal]/2: "A declaration whose declarator-id is a
       literal-operator-id shall be a declaration of a namespace-scope
       function or function template" */
    if (x.kind != entity::Kind::Function || !is_namespace(x.enclosing))
        return ill_formed(n,
                          "a declaration whose declarator-id is a "
                          "literal-operator-id shall be a declaration of a "
                          "namespace-scope function",
                          "over.literal");
    /* /6: "Literal operators and literal operator templates shall not have
       C language linkage." */
    if (x.c_language_linkage || c_language)
        return ill_formed(n,
                          "literal operators shall not have C language "
                          "linkage",
                          "over.literal");
    /* /3: "If a parameter has a default argument ([dcl.fct.default]), the
       program is ill-formed." */
    if (x.details().default_arguments)
        return ill_formed(n,
                          "a literal operator's parameter shall not have a "
                          "default argument",
                          "over.literal");
    /* /3: "The declaration of a literal operator shall have a
       parameter-declaration-clause equivalent to one of the following:
       const char*, unsigned long long int, long double, char, wchar_t,
       char8_t, char16_t, char32_t, const char*, std::size_t, const
       wchar_t*, std::size_t, const char8_t*, std::size_t, const
       char16_t*, std::size_t, const char32_t*, std::size_t" */
    const struct type &function = type_table[x.type.unqualified()];
    /* [over.literal]/5: a literal operator template specialization has an
       empty parameter-declaration-clause */
    if (x.instantiation && !function.parameter_count)
        return analysis_result::WellFormed;
    CheckedSpan<const qualified_type> parameters =
        type_table.parameters(x.type.unqualified());
    auto character = [](FundamentalType t) {
        return t == FundamentalType::char_ || t == FundamentalType::wchar_t_ ||
               t == FundamentalType::char8_t_ ||
               t == FundamentalType::char16_t_ ||
               t == FundamentalType::char32_t_;
    };
    auto const_character_pointer = [&](qualified_type t) -> FundamentalType {
        const struct type &p = type_table[t.unqualified()];
        if (p.kind != type::Kind::Pointer || p.operand.cv() != cv_const)
            return FundamentalType::none;
        FundamentalType c = fundamental_of(p.operand);
        if (!character(c))
            return FundamentalType::none;
        return c;
    };
    bool fits = false;
    if (function.parameter_count == 1 && !function.variadic) {
        FundamentalType t = fundamental_of(parameters[0]);
        fits = t == FundamentalType::unsigned_long_long_int ||
               t == FundamentalType::long_double || character(t) ||
               const_character_pointer(parameters[0]) == FundamentalType::char_;
    } else if (function.parameter_count == 2 && !function.variadic) {
        /* std::size_t is unsigned long on the targets analysis has */
        fits =
            const_character_pointer(parameters[0]) != FundamentalType::none &&
            fundamental_of(parameters[1]) == FundamentalType::unsigned_long_int;
    }
    if (!fits)
        return ill_formed(n,
                          "the declaration of a literal operator shall have "
                          "one of the parameter-declaration-clauses of "
                          "[over.literal]/3",
                          "over.literal");
    return analysis_result::WellFormed;
}

/*
 * [lex.ext]/2: "A user-defined-literal is treated as a call to a literal
 * operator or literal operator template ([over.literal]).  To determine the
 * form of this call for a given user-defined-literal L with ud-suffix X,
 * the literal-operator-id whose literal suffix identifier is X is looked up
 * in the context of L using the rules for unqualified name lookup
 * ([basic.lookup.unqual]).  Let S be the set of declarations found by this
 * lookup.  S shall not be empty."
 */
analysis_result semantic_analysis::user_defined_literal(token_index t,
                                                        ExpressionMeaning &m)
{
    const Token &k = tokens[t];
    if (operators_held)
        /* a literal operator (template) analysis did not follow */
        return not_supported_because(current_declaration, "lex.ext",
                                     "a user-defined literal while an operator "
                                     "declaration was not analysed");
    OwnedBuffer spelling, suffix, number;
    tokens.spelling(t, spelling.get());
    bool numeric = k.preprocessing_kind == PreprocessingTokenKind::PpNumber;
    if (numeric) {
        uint32_t at = tokens.files.value_of(k).ud_suffix_offset;
        if (!at || at >= spelling.size() || spelling.size() != k.extent)
            return not_supported_because(current_declaration, "lex.ext",
                                         "a user-defined numeric literal whose "
                                         "suffix cannot be separated");
        common::buffer_append(number.get(), spelling.data(), at);
        common::buffer_append(suffix.get(), spelling.data() + at,
                              spelling.size() - at);
    } else {
        suffix_after_quote(spelling, suffix);
    }
    if (!suffix.size())
        return not_supported_because(
            current_declaration, "lex.ext",
            "a user-defined literal with an empty suffix");
    uint32_t name = literal_operator_name(suffix.data(), suffix.size());
    OwnedArray<entity_index> declared;
    LookupResult found = with_value(collected_names, &declared, [&] {
        return lookup_unqualified(name, LookupFilter::Any);
    });
    if (found.ambiguous)
        return not_supported_because(
            current_declaration, "lex.ext",
            "a user-defined literal whose operator lookup is ambiguous");
    /* [namespace.udir]/6: literal operators of several namespaces (std's
       string_literals and chrono_literals operator""s, nominated by using
       namespace std) are one overload set */
    OwnedArray<entity_index> set;
    bool several =
        !lookup_horizon && functions_of_several_namespaces(found, declared);
    if (several) {
        for (entity_index d : declared)
            overload_set(d, set);
        /* [over.match.best]/3: two functions of the same parameters (of
           different namespaces) are equally good for every literal: the
           call is ambiguous */
        for (size_t i = 0; i < set.size(); i++)
            for (size_t j = i + 1; j < set.size(); j++)
                if (set[i] != set[j] &&
                    same_parameters(type_table,
                                    entity_table[set[i]].type.unqualified(),
                                    entity_table[set[j]].type.unqualified()))
                    return ill_formed_at_token(
                        t,
                        "overload resolution fails when no viable function "
                        "is better than all other viable functions, and the "
                        "invocation is ill-formed",
                        "over.match.best");
        found = LookupResult();
        found.entity = set[0];
    }
    entity_index held_templates = 0;
    if (found.unknown) {
        if (!function_template_of(found.unknown_entity))
            return not_supported_because(
                current_declaration, "lex.ext",
                "a user-defined literal whose operator name has an unanalysed "
                "declaration");
        held_templates = found.unknown_entity;
    }
    if (!found.entity && !held_templates)
        return ill_formed_at_token(t,
                                   "the set of declarations found by the "
                                   "lookup of a user-defined-literal's "
                                   "literal operator shall not be empty",
                                   "lex.ext");
    if (found.entity && !several) {
        if (entity_table[found.entity].kind != entity::Kind::Function ||
            !is_namespace(entity_table[found.entity].enclosing))
            return not_supported_because(
                current_declaration, "lex.ext",
                "a literal operator that is not a namespace-scope function");
        overload_set(found.entity, set);
    }
    OwnedArray<ExpressionMeaning> arguments;
    entity_index chosen = 0;
    auto with_parameter = [&](FundamentalType p) {
        for (entity_index f : set) {
            const struct type &ft =
                type_table[entity_table[f].type.unqualified()];
            if (ft.parameter_count == 1 &&
                fundamental_of(type_table.parameters(
                    entity_table[f].type.unqualified())[0]) == p)
                return f;
        }
        return entity_index{};
    };
    if (numeric) {
        /* [lex.ext]/3: "If L is a user-defined-integer-literal, let n be the
           literal without its ud-suffix.  If S contains a literal operator
           with parameter type unsigned long long, the literal L is treated
           as a call of the form operator "" X(nULL)" */
        const char *s = number.data();
        size_t length = number.size();
        unsigned base = 10;
        size_t i = 0;
        if (length > 1 && s[0] == '0' && (s[1] == 'x' || s[1] == 'X')) {
            base = 16;
            i = 2;
        } else if (length > 1 && s[0] == '0' && (s[1] == 'b' || s[1] == 'B')) {
            base = 2;
            i = 2;
        } else if (length > 1 && s[0] == '0') {
            base = 8;
            i = 1;
        }
        bool floating = false;
        for (size_t j = 0; j < length; j++) {
            char c = s[j];
            if (c == '.' || (base != 16 && (c == 'e' || c == 'E')) ||
                (base == 16 && (c == 'p' || c == 'P')))
                floating = true;
        }
        if (floating && with_parameter(FundamentalType::long_double))
            return floating_literal_call(
                t, s, length, with_parameter(FundamentalType::long_double), m);
        /* /3: "Otherwise, S shall contain a raw literal operator or a
           numeric literal operator template but not both.  If S contains a
           raw literal operator, the literal L is treated as a call of the
           form operator "" X("n")" */
        entity_index raw = {};
        for (entity_index f : set) {
            const struct type &ft =
                type_table[entity_table[f].type.unqualified()];
            if (ft.parameter_count != 1)
                continue;
            const qualified_type p0 =
                type_table.parameters(entity_table[f].type.unqualified())[0];
            const struct type &pr = type_table[p0.unqualified()];
            if (pr.kind == type::Kind::Pointer && pr.operand.cv() == cv_const &&
                fundamental_of(pr.operand) == FundamentalType::char_)
                raw = f;
        }
        if (raw && !with_parameter(FundamentalType::unsigned_long_long_int)) {
            const qualified_type element = qualified_type::make(
                type_table.fundamental(FundamentalType::char_), cv_const);
            ExpressionMeaning str;
            str.type = qualified_type::make(
                type_table.array_of(element, static_cast<uint64_t>(length) + 1),
                cv_none);
            str.category = ValueCategory::Lvalue;
            str.evaluation = constness::Constant;
            str.node = expression_node(
                SemanticNode::Kind::predefined_name, str, t, 0, 0,
                static_cast<uint8_t>(PredefinedNameForm::RawLiteral));
            arguments.append(str);
            analysis_result rr =
                call_function(current_declaration, t, raw, arguments, m);
            if (rr == analysis_result::WellFormed)
                used(t, raw);
            return rr;
        }
        unsigned __int128 value = 0;
        for (; i < length; i++) {
            char c = s[i];
            unsigned digit = base;
            if (c == '\'')
                continue;
            if (c >= '0' && c <= '9')
                digit = static_cast<unsigned>(c - '0');
            else if (c >= 'a' && c <= 'f')
                digit = static_cast<unsigned>(c - 'a' + 10);
            else if (c >= 'A' && c <= 'F')
                digit = static_cast<unsigned>(c - 'A' + 10);
            if (digit >= base)
                /* a user-defined-floating-point-literal ([lex.ext]/4) */
                return not_supported_because(current_declaration, "lex.ext",
                                             "a user-defined floating literal "
                                             "for a literal operator template");
            value = value * base + digit;
            if (value > UINT64_MAX)
                return not_supported_because(current_declaration, "lex.ext",
                                             "a user-defined integer literal "
                                             "whose value exceeds 64 bits");
        }
        chosen = with_parameter(FundamentalType::unsigned_long_long_int);
        if (chosen) {
            arguments.append(
                integer_constant(FundamentalType::unsigned_long_long_int,
                                 static_cast<uint64_t>(value), t));
        } else if (held_templates) {
            /* [lex.ext]/3: a numeric literal operator template:
               operator "" X<'c1', 'c2', ...>() */
            OwnedArray<template_ref> group;
            function_template_overloads(held_templates, group);
            if (group.size() != 1)
                return not_supported_because(
                    current_declaration, "lex.ext",
                    "a numeric literal operator template with more than one "
                    "overload");
            template_ref ft = group[0];
            OwnedArray<TemplateArgument> chars;
            qualified_type char_type = qualified_type::make(
                type_table.fundamental(FundamentalType::char_), cv_none);
            for (auto entry : common::vspan(s, length)) {
                if (entry == '\'')
                    continue;
                TemplateArgument ch;
                ch.kind = TemplateArgument::KindT::value;
                ch.type = char_type;
                ch.value =
                    static_cast<uint64_t>(static_cast<unsigned char>(entry));
                chars.append(ch);
            }
            TemplateArgument pack = make_pack({chars.data(), chars.size()});
            VTRY(ir,
                 instantiate(current_declaration, function_templates[ft].entity,
                             &pack, 1, chosen));
        } else {
            return not_supported_because(
                current_declaration, "lex.ext",
                "a numeric literal with no usable literal operator form");
        }
    } else if (k.preprocessing_kind ==
               PreprocessingTokenKind::UserDefinedCharacterLiteral) {
        /* /6: "S shall contain a literal operator ([over.literal]) whose
           only parameter has the type of ch and the literal L is treated as
           a call of the form operator "" X(ch)" */
        if (!k.value_known || !fundamental_type_is_integral(k.type))
            return not_supported_because(current_declaration, "lex.ext",
                                         "a user-defined character literal of "
                                         "unknown value or non-integral type");
        chosen = with_parameter(k.type);
        if (!chosen)
            return ill_formed_at_token(t,
                                       "S shall contain a literal operator "
                                       "whose only parameter has the type of "
                                       "the character literal",
                                       "lex.ext");
        arguments.append(
            integer_constant(k.type,
                             integer_wrap(tokens.files.behavior, k.type,
                                          tokens.files.value_of(k).value),
                             t));
    } else {
        /* /5: "let str be the literal without its ud-suffix and let len be
           the number of code units in str (i.e., its length excluding the
           terminating null character). ... Otherwise, the literal L is
           treated as a call of the form operator "" X(str, len)" */
        ExpressionMeaning str;
        if (!k.value_known || !string_literal_meaning(t, str))
            return not_supported_because(
                current_declaration, "lex.ext",
                "a user-defined string literal whose value is not available");
        str.node = expression_node(SemanticNode::Kind::string_literal, str, t);
        arguments.append(str);
        arguments.append(
            integer_constant(FundamentalType::unsigned_long_int,
                             tokens.files.value_of(k).string_length, t));
        OwnedArray<OverloadCandidate> candidates;
        function_candidates(set, false, candidates);
        size_t index = 0;
        VTRY(r, best_viable_function(current_declaration, candidates,
                                     none_value, arguments, index));
        chosen = set[index];
    }
    /* the call's node is the literal's own: its first token */
    analysis_result r =
        call_function(current_declaration, t, chosen, arguments, m);
    if (r == analysis_result::WellFormed)
        used(t, chosen);
    return r;
}

/*
 * [lex.ext]/4: "If L is a user-defined-floating-point-literal, let f be the
 * literal without its ud-suffix.  If S contains a literal operator with
 * parameter type long double, the literal L is treated as a call of the
 * form operator "" X(fL)".  The argument is a constant when a double holds
 * fL exactly (as the analysis keeps a long double literal).
 */
analysis_result semantic_analysis::floating_literal_call(token_index t,
                                                         const char *s,
                                                         size_t length,
                                                         entity_index chosen,
                                                         ExpressionMeaning &m)
{
    OwnedBuffer digits;
    for (auto entry : common::vspan(s, length))
        if (entry != '\'')
            common::buffer_append(digits.get(), &entry, 1);
    unsigned __int128 wide = common::softfloat_parse_with_precision(
        digits.data(), digits.size(),
        tokens.files.behavior.long_double_fraction_bits);
    double d = common::softfloat_to_double(wide);
    if (common::softfloat_of_double(d) != wide)
        return not_supported_because(current_declaration, "lex.ext",
                                     "a user-defined floating literal whose "
                                     "value a double does not hold");
    ExpressionMeaning argument;
    argument.type = qualified_type::make(
        type_table.fundamental(FundamentalType::long_double), cv_none);
    argument.category = ValueCategory::Prvalue;
    argument.evaluation = constness::Constant;
    argument.beyond_integral_constant = true;
    memcpy(&argument.value, &d, sizeof d);
    argument.node = expression_node(SemanticNode::Kind::constant, argument, t);
    OwnedArray<ExpressionMeaning> arguments;
    arguments.append(argument);
    /* the call's node is the literal's own: its first token */
    analysis_result r =
        call_function(current_declaration, t, chosen, arguments, m);
    if (r == analysis_result::WellFormed)
        used(t, chosen);
    return r;
}

} // namespace cplusplus
