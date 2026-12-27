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
#include "common/int128.h"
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

uint32_t SemanticAnalysis::literal_operator_name(const char *suffix,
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
AnalysisResult SemanticAnalysis::literal_operator_id(LiteralOperatorId id,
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
    return AnalysisResult::WellFormed;
}

AnalysisResult SemanticAnalysis::literal_operator_declaration(SyntaxRef n,
                                                              EntityIndex f)
{
    const Entity &x = entity_table[f];
    /* [over.literal]/2: "A declaration whose declarator-id is a
       literal-operator-id shall be a declaration of a namespace-scope
       function or function template" */
    if (x.kind != Entity::Kind::Function || !is_namespace(x.enclosing))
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
    const struct Type &function = type_table[x.type.unqualified()];
    /* [over.literal]/5: a literal operator template specialization has an
       empty parameter-declaration-clause */
    if (x.instantiation && !function.parameter_count)
        return AnalysisResult::WellFormed;
    CheckedSpan<const QualifiedType> parameters =
        type_table.parameters(x.type.unqualified());
    auto character = [](FundamentalType t) {
        return t == FundamentalType::Char || t == FundamentalType::WcharT ||
               t == FundamentalType::Char8T || t == FundamentalType::Char16T ||
               t == FundamentalType::Char32T;
    };
    auto const_character_pointer = [&](QualifiedType t) -> FundamentalType {
        const struct Type &p = type_table[t.unqualified()];
        if (p.kind != Type::Kind::Pointer || p.operand.cv() != cv_const)
            return FundamentalType::None;
        FundamentalType c = fundamental_of(p.operand);
        if (!character(c))
            return FundamentalType::None;
        return c;
    };
    bool fits = false;
    if (function.parameter_count == 1 && !function.variadic) {
        FundamentalType t = fundamental_of(parameters[0]);
        fits = t == FundamentalType::UnsignedLongLongInt ||
               t == FundamentalType::LongDouble || character(t) ||
               const_character_pointer(parameters[0]) == FundamentalType::Char;
    } else if (function.parameter_count == 2 && !function.variadic) {
        /* std::size_t follows the target data model. */
        fits =
            const_character_pointer(parameters[0]) != FundamentalType::None &&
            fundamental_of(parameters[1]) == size_fundamental_type();
    }
    if (!fits)
        return ill_formed(n,
                          "the declaration of a literal operator shall have "
                          "one of the parameter-declaration-clauses of "
                          "[over.literal]/3",
                          "over.literal");
    return AnalysisResult::WellFormed;
}

/* [lex.ext]/5: the specialization of the literal operator template declared
   as held for which the string literal t without its ud-suffix is a
   well-formed template-argument; false where there is none */
bool SemanticAnalysis::string_operator_template(TokenIndex t, EntityIndex held,
                                                EntityIndex &chosen)
{
    OwnedArray<TemplateRef> group;
    function_template_overloads(held, group);
    ScopedValue<TokenIndex> without_suffix(literal_as_argument, t);
    for (TemplateRef ft : group) {
        const FunctionTemplate declared = function_templates[ft];
        TemplateParameterParts form;
        if (declared.parameter_count != 1 ||
            !template_parameter_form(
                template_parameter_nodes[declared.first_parameter], form) ||
            form.type || form.template_template || form.pack)
            continue;
        SubstitutionMark mark = mark_substitution();
        TemplateArgument str;
        AnalysisResult r = AnalysisResult::WellFormed;
        {
            ScopedValue<unsigned> substitution(substituting, substituting + 1);
            r = template_argument_for(current_declaration, ft, 0,
                                      SyntaxElement::from_token(t), &str, str);
        }
        if (r != AnalysisResult::WellFormed) {
            undo_substitution(mark);
            continue;
        }
        if (instantiate(current_declaration, declared.entity, &str, 1,
                        chosen) == AnalysisResult::WellFormed)
            return true;
    }
    chosen = {};
    return false;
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
AnalysisResult SemanticAnalysis::user_defined_literal(TokenIndex t,
                                                      ExpressionMeaning &m)
{
    const Token &k = tokens[t];
    /* (the str of operator "" X<str>(), below) */
    if (literal_as_argument && literal_as_argument == t) {
        if (!k.value_known || !string_literal_meaning(t, m))
            return not_supported_because(
                current_declaration, "lex.ext",
                "a user-defined string literal whose value is not available");
        m.node = expression_node(SemanticNode::Kind::StringLiteral, m, t);
        return AnalysisResult::WellFormed;
    }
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
        if (!at || at >= spelling.size() ||
            spelling.size() != tokens.preprocessing(t).extent)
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
    OwnedArray<EntityIndex> declared;
    LookupResult found = with_value(collected_names, declared, [&] {
        return lookup_unqualified(name, LookupFilter::Any);
    });
    if (found.ambiguous)
        return not_supported_because(
            current_declaration, "lex.ext",
            "a user-defined literal whose operator lookup is ambiguous");
    /* [namespace.udir]/6: literal operators of several namespaces (std's
       string_literals and chrono_literals operator""s, nominated by using
       namespace std) are one overload set */
    OwnedArray<EntityIndex> set;
    bool several =
        !lookup_horizon && functions_of_several_namespaces(found, declared);
    if (several) {
        for (EntityIndex d : declared)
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
    EntityIndex held_templates = 0;
    if (found.unknown) {
        if (!function_template_of(found.unknown_entity))
            return not_supported_because(
                current_declaration, "lex.ext",
                "a user-defined literal whose operator name has an unanalysed "
                "declaration");
        held_templates = found.unknown_entity;
    }
    /* [ext:gnu_complex] clang reads 2il with no operator""il as the
       imaginary constant */
    if (!found.entity && !held_templates && imaginary_literal(t))
        return not_supported_because(
            current_declaration, "ext.gnu",
            "an imaginary literal with a user-defined suffix");
    if (!found.entity && !held_templates)
        return ill_formed_at_token(t,
                                   "the set of declarations found by the "
                                   "lookup of a user-defined-literal's "
                                   "literal operator shall not be empty",
                                   "lex.ext");
    if (found.entity && !several) {
        if (entity_table[found.entity].kind != Entity::Kind::Function ||
            !is_namespace(entity_table[found.entity].enclosing))
            return not_supported_because(
                current_declaration, "lex.ext",
                "a literal operator that is not a namespace-scope function");
        overload_set(found.entity, set);
    }
    OwnedArray<ExpressionMeaning> arguments;
    EntityIndex chosen = 0;
    auto with_parameter = [&](FundamentalType p) {
        for (EntityIndex f : set) {
            const struct Type &ft =
                type_table[entity_table[f].type.unqualified()];
            if (ft.parameter_count == 1 &&
                fundamental_of(type_table.parameters(
                    entity_table[f].type.unqualified())[0]) == p)
                return f;
        }
        return EntityIndex{};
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
        if (floating && with_parameter(FundamentalType::LongDouble))
            return floating_literal_call(
                t, s, length, with_parameter(FundamentalType::LongDouble), m);
        /* /3: "Otherwise, S shall contain a raw literal operator or a
           numeric literal operator template but not both.  If S contains a
           raw literal operator, the literal L is treated as a call of the
           form operator "" X("n")" */
        EntityIndex raw = {};
        for (EntityIndex f : set) {
            const struct Type &ft =
                type_table[entity_table[f].type.unqualified()];
            if (ft.parameter_count != 1)
                continue;
            const QualifiedType p0 =
                type_table.parameters(entity_table[f].type.unqualified())[0];
            const struct Type &pr = type_table[p0.unqualified()];
            if (pr.kind == Type::Kind::Pointer && pr.operand.cv() == cv_const &&
                fundamental_of(pr.operand) == FundamentalType::Char)
                raw = f;
        }
        if (raw && !with_parameter(FundamentalType::UnsignedLongLongInt)) {
            const QualifiedType element = QualifiedType::make(
                type_table.fundamental(FundamentalType::Char), cv_const);
            ExpressionMeaning str;
            str.type = QualifiedType::make(
                type_table.array_of(element, static_cast<uint64_t>(length) + 1),
                cv_none);
            str.category = ValueCategory::Lvalue;
            str.evaluation = Constness::Constant;
            str.node = expression_node(
                SemanticNode::Kind::PredefinedName, str, t, 0, 0,
                static_cast<uint8_t>(PredefinedNameForm::RawLiteral));
            arguments.append(str);
            AnalysisResult rr =
                call_function(current_declaration, t, raw, arguments, m);
            if (rr == AnalysisResult::WellFormed)
                used(t, raw);
            return rr;
        }
        common::UInt128 value = 0;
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
        chosen = with_parameter(FundamentalType::UnsignedLongLongInt);
        if (chosen) {
            arguments.append(
                integer_constant(FundamentalType::UnsignedLongLongInt,
                                 static_cast<uint64_t>(value), t));
        } else if (held_templates) {
            /* [lex.ext]/3: a numeric literal operator template:
               operator "" X<'c1', 'c2', ...>() */
            OwnedArray<TemplateRef> group;
            function_template_overloads(held_templates, group);
            if (group.size() != 1)
                return not_supported_because(
                    current_declaration, "lex.ext",
                    "a numeric literal operator template with more than one "
                    "overload");
            TemplateRef ft = group[0];
            OwnedArray<TemplateArgument> chars;
            QualifiedType char_type = QualifiedType::make(
                type_table.fundamental(FundamentalType::Char), cv_none);
            for (auto entry : common::vspan(s, length)) {
                if (entry == '\'')
                    continue;
                TemplateArgument ch;
                ch.kind = TemplateArgument::KindT::Value;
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
    } else if (held_templates &&
               string_operator_template(t, held_templates, chosen)) {
        /* /5: "If S contains a literal operator template with a non-type
           template parameter for which str is a well-formed
           template-argument, the literal L is treated as a call of the
           form operator "" X<str>()" */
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
        str.node = expression_node(SemanticNode::Kind::StringLiteral, str, t);
        arguments.append(str);
        arguments.append(
            integer_constant(size_fundamental_type(),
                             tokens.files.value_of(k).string_length, t));
        OwnedArray<OverloadCandidate> candidates;
        function_candidates(set, false, candidates);
        size_t index = 0;
        VTRY(r, best_viable_function(current_declaration, candidates,
                                     none_value, arguments, index));
        chosen = set[index];
    }
    /* the call's node is the literal's own: its first token */
    AnalysisResult r =
        call_function(current_declaration, t, chosen, arguments, m);
    if (r == AnalysisResult::WellFormed)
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
AnalysisResult SemanticAnalysis::floating_literal_call(TokenIndex t,
                                                       const char *s,
                                                       size_t length,
                                                       EntityIndex chosen,
                                                       ExpressionMeaning &m)
{
    OwnedBuffer digits;
    for (auto entry : common::vspan(s, length))
        if (entry != '\'')
            common::buffer_append(digits.get(), &entry, 1);
    common::UInt128 wide = common::softfloat_parse_with_precision(
        digits.data(), digits.size(),
        tokens.files.behavior.long_double_fraction_bits);
    double d = common::softfloat_to_double(wide);
    if (common::softfloat_of_double(d) != wide)
        return not_supported_because(current_declaration, "lex.ext",
                                     "a user-defined floating literal whose "
                                     "value a double does not hold");
    ExpressionMeaning argument;
    argument.type = QualifiedType::make(
        type_table.fundamental(FundamentalType::LongDouble), cv_none);
    argument.category = ValueCategory::Prvalue;
    argument.evaluation = Constness::Constant;
    argument.beyond_integral_constant = true;
    memcpy(&argument.value, &d, sizeof d);
    argument.node = expression_node(SemanticNode::Kind::Constant, argument, t);
    OwnedArray<ExpressionMeaning> arguments;
    arguments.append(argument);
    /* the call's node is the literal's own: its first token */
    AnalysisResult r =
        call_function(current_declaration, t, chosen, arguments, m);
    if (r == AnalysisResult::WellFormed)
        used(t, chosen);
    return r;
}

} // namespace cplusplus
