/*
 * mangling/expressions.cpp: [abi:expressions] and [abi:mangling.literal]: what the four sources of
 * expressions share, and the refusals.
 */
#include <array>
#include "mangling-internal.h"

namespace cplusplus
{

/*
 * [abi:expressions]:
 *
 *     <expression> ::= cl <expression>+ E
 *                  ::= dt <expression> <unresolved-name>
 *                  ::= pt <expression> <unresolved-name>
 *                  ::= <function-param>
 *                  ::= <expr-primary>
 *
 * Binary arithmetic uses <binary operator-name> followed by both operands.
 * The literal form here is a decimal int.
 *
 * For a named callee or member, the supported <unresolved-name> is a
 * <simple-id> consisting of a <source-name>.
 *
 * [abi:mangle.function-param]:
 *
 *     <function-param> ::= fp <top-level CV-qualifiers> _
 *                      ::= fp <top-level CV-qualifiers> <parameter-2 non-negative number> _
 *
 * The function parameter forms below omit the CV-qualifiers.
 */
/* [abi:expressions]' <expr-primary> of a variable the template's scope
   declares, written unqualified: L_Z <encoding> E; false for another name */
bool ItaniumMangler::expr_primary_of_variable(EntityIndex t, SyntaxElement name)
{
    if (!name.is_token() || !name.is_identifier() || !t)
        return false;
    uint32_t id = analysis.token_identifier(name.token());
    EntityIndex target = 0;
    /* (a member's own requires-clause: its class's members first) */
    if (constraint_members)
        target = analysis.entity_table.find(constraint_members, id);
    for (EntityIndex s = analysis.entity_table[t].enclosing; !target;
         s = analysis.entity_table[s].enclosing) {
        target = analysis.entity_table.find(s, id);
        if (!s)
            break;
    }
    if (!target || analysis.entity_table[target].kind != Entity::Kind::Variable)
        return false;
    EntityIndex of = analysis.entity_table[target].enclosing;
    if (of && analysis.entity_table[of].kind == Entity::Kind::ClassType &&
        analysis.entity_table[of].instantiation)
        return expr_primary_of_pattern_member(target);
    return expr_primary_external(analysis.declared_of(target));
}

/* [impl.clang] a member of a partial specialization is named through its
   template-id, the arguments in the partial specialization's own
   parameters; nothing for a member of the primary template */
bool ItaniumMangler::partial_pattern_args(EntityIndex specialization)
{
    uint32_t count =
        analysis.partial_pattern_count(analysis.class_of(specialization));
    if (!count)
        return true;
    /* (the class's level: T_, not a leveled parameter) */
    ScopedValue<EntityIndex> in_level(leveled_template, EntityIndex());
    enc.write(Terminal::ITemplateArgs);
    for (uint32_t i = 0; i < count; i++) {
        QualifiedType argument;
        bool is_value = false;
        uint64_t value = 0;
        if (!analysis.partial_pattern_argument(
                analysis.class_of(specialization), i, argument, is_value,
                value))
            return refuse("a partial specialization's argument in a "
                          "requires-clause");
        if (is_value) {
            if (!expr_primary_value(argument, false, value))
                return false;
        } else if (!type(argument)) {
            return false;
        }
    }
    enc.write(Terminal::EEnd);
    return true;
}

/* [impl.clang] a member of a class template as its member template's
   requires-clause names it, in the template itself:

       L_Z N <namespace prefix> <source-name> <source-name> E E

   the templated class's name without template-args, a candidate apart from
   the template's as a prefix */
bool ItaniumMangler::expr_primary_of_pattern_member(EntityIndex member)
{
    const Entities &table = analysis.entity_table;
    EntityIndex of = table[member].enclosing;
    EntityIndex written = analysis.specialized_template(of);
    EntityIndex space = table[of].enclosing;
    if (space && table[space].kind != Entity::Kind::NamespaceEntity)
        return refuse("a member of a member class template in a "
                      "requires-clause");
    enc.write(Terminal::LZExternalName);
    enc.write(Terminal::NNestedName);
    size_t seen = enc.candidate_count();
    for (size_t i = 0; i < enc.candidate_count(); i++)
        if (enc.candidate_at(i).pattern && enc.candidate_at(i).scope == written)
            seen = i;
    if (analysis.partial_pattern_count(analysis.class_of(of))) {
        /* (with template-args: the template's name, the candidate it is
           anywhere) */
        if (!substitution(analysis.declared_of(written))) {
            if (space && !prefix(analysis.scope_at(space)))
                return false;
            if (!source_name(table[of].name))
                return false;
            ManglingCandidate c;
            c.scope = written;
            enc.add_candidate(c);
        }
    } else if (seen < enc.candidate_count()) {
        enc.substitution(seen);
    } else {
        if (space && !prefix(analysis.scope_at(space)))
            return false;
        if (!source_name(table[of].name))
            return false;
        ManglingCandidate c;
        c.scope = written;
        c.pattern = true;
        enc.add_candidate(c);
    }
    if (!partial_pattern_args(of))
        return false;
    if (!source_name(table[member].name))
        return false;
    enc.write(Terminal::EEnd);
    enc.write(Terminal::EEnd);
    return true;
}

/* the construct the mangler has no rule for, the first one only (the
   innermost that failed): what, in mangling_part */
bool ItaniumMangler::refuse(const char *what)
{
    if (!refused[0]) {
        refused = what;
        refused_in = mangling_part;
    }
    return false;
}

/* a dependent expression not mangled: its tokens as written (up to 60
   characters) and its kind */
void ItaniumMangler::refuse_expression(SyntaxElement x)
{
    if (refused[0])
        return;
    refused_text.clear();
    common::buffer_string_append(refused_text.get(), "the expression '");
    /* (a token element's own token: it has no first_token) */
    TokenIndex first = 0, end = 0;
    if (x.is_node()) {
        first = x.first_token();
        end = x.end_token();
    } else {
        first = x.token();
        end = first + 1;
    }
    for (TokenIndex t = first; t < end; t++) {
        if (refused_text.size() > 70) {
            common::buffer_string_append(refused_text.get(), " ...");
            break;
        }
        if (t != first)
            common::buffer_string_append(refused_text.get(), " ");
        OwnedBuffer spelled;
        analysis.token_spelling(t, spelled.get());
        common::buffer_append(refused_text.get(), spelled.data(),
                              spelled.size());
    }
    common::buffer_string_append(refused_text.get(), "'");
    if (x.is_node()) {
        common::buffer_string_append(refused_text.get(), " (");
        common::buffer_string_append(refused_text.get(),
                                     syntax_kind_name(x.kind()));
        common::buffer_string_append(refused_text.get(), ")");
    }
    common::buffer_append(refused_text.get(), "", 1);
    refuse(refused_text.data());
}

/* [abi:mangling.literal] an enumerator named in a dependent expression: its
   value, L <type> <value> E, the type its enumeration (as clang) */
bool ItaniumMangler::expr_primary_of_enumerator(sema::Declared e)
{
    QualifiedType of = analysis.entity_table[e].type;
    uint64_t magnitude = 0;
    bool negative =
        analysis.enumerator_value(analysis.enumerator_of(e), magnitude);
    return expr_primary_value(of, negative, magnitude);
}

/* [abi:mangling.literal] an integer-literal: L <type> <value> E, the type
   the first of [lex.icon]'s table that holds it (long is as wide as a
   pointer), the value in decimal */
bool ItaniumMangler::expr_primary_of_integer_literal(TokenIndex token)
{
    OwnedBuffer spelling;
    analysis.token_spelling(token, spelling.get());
    const char *p = spelling.data();
    const char *end = p + spelling.size();
    unsigned base = 10;
    if (end - p > 1 && p[0] == '0') {
        base = 8;
        if (p[1] == 'x' || p[1] == 'X') {
            base = 16;
            p += 2;
        } else if (p[1] == 'b' || p[1] == 'B') {
            base = 2;
            p += 2;
        }
    }
    uint64_t value = 0;
    bool digits = false;
    for (; p < end; p++) {
        unsigned digit = base;
        if (*p >= '0' && *p <= '9')
            digit = static_cast<unsigned>(*p - '0');
        else if (*p >= 'a' && *p <= 'f')
            digit = static_cast<unsigned>(*p - 'a') + 10;
        else if (*p >= 'A' && *p <= 'F')
            digit = static_cast<unsigned>(*p - 'A') + 10;
        else if (*p == '\'')
            continue;
        if (digit >= base)
            break;
        if (value > (UINT64_MAX - digit) / base)
            return false;
        value = value * base + digit;
        digits = true;
    }
    bool is_unsigned = false;
    unsigned longs = 0;
    for (; p < end; p++) {
        if (*p == 'u' || *p == 'U')
            is_unsigned = true;
        else if (*p == 'l' || *p == 'L')
            longs++;
        else
            return false;
    }
    if (!digits || longs > 2)
        return false;
    /* int, unsigned, long, unsigned long, long long, unsigned long long */
    static const auto ranks = std::to_array<const FundamentalType>({
        FundamentalType::Int,
        FundamentalType::UnsignedInt,
        FundamentalType::LongInt,
        FundamentalType::UnsignedLongInt,
        FundamentalType::LongLongInt,
        FundamentalType::UnsignedLongLongInt,
    });
    unsigned long_bits = static_cast<unsigned>(analysis.pointer_size()) * 8;
    const auto widths = std::to_array<const unsigned>({32, long_bits, 64});
    for (unsigned rank = longs; rank < 3; rank++) {
        for (unsigned u = 0; u < 2; u++) {
            /* a decimal literal without u is never unsigned */
            if (u != static_cast<unsigned>(is_unsigned) &&
                (is_unsigned || base == 10))
                continue;
            unsigned bits = widths[rank] - 1 + u;
            if (bits < 64 && value >> bits)
                continue;
            expr_primary_value(ranks[rank * 2 + u], false, value);
            return true;
        }
    }
    return false;
}

/*
 * The shapes the four sources of expressions (expressions-*.cpp) share.
 * [abi:expressions]:
 *
 *     <expr-primary> ::= L _Z <encoding> E
 *
 * an object or function named by its external name.
 */
bool ItaniumMangler::expr_primary_external(sema::Declared e)
{
    enc.write(Terminal::LZExternalName);
    if (!encoding(e))
        return false;
    enc.write(Terminal::EEnd);
    return true;
}

/*
 * [abi:expressions]:
 *
 *     <expr-primary> ::= L <type> <value number> E
 *
 * [abi:mangling.literal]: the value in decimal, n before a negative one's
 * magnitude (a bool's 0 or 1).
 */
bool ItaniumMangler::expr_primary_value(QualifiedType t, bool negative,
                                        uint64_t magnitude)
{
    enc.write(Terminal::LExprPrimary);
    return type(t) && expr_primary_end(negative, magnitude);
}

bool ItaniumMangler::expr_primary_value(FundamentalType t, bool negative,
                                        uint64_t magnitude)
{
    enc.write(Terminal::LExprPrimary);
    return builtin_type(t) && expr_primary_end(negative, magnitude);
}

/* (the value and E after the type) */
bool ItaniumMangler::expr_primary_end(bool negative, uint64_t magnitude)
{
    enc.value_number(negative, magnitude);
    enc.write(Terminal::EEnd);
    return true;
}

/* [abi:expressions] <expr-primary> ::= L <nullptr type> E, nullptr's
   ([abi:mangling.literal]: its type alone) */
void ItaniumMangler::expr_primary_nullptr()
{
    enc.write(Terminal::LExprPrimary);
    builtin_type(FundamentalType::StdNullptrT);
    enc.write(Terminal::EEnd);
}

/* [abi:mangle.function-param]:

       <function-param> ::= fp <top-level CV-qualifiers> _
                        ::= fp <top-level CV-qualifiers> <parameter-2 non-negative number> _

   the parameter at position (from 1); outer, [impl.clang] a
   requires-expression's in a template-head's requires-clause, written fL0p */
void ItaniumMangler::function_param(uint32_t position, Qualifiers cv,
                                    bool outer)
{
    if (outer) {
        enc.write(Terminal::FLOuterFunctionParam);
        enc.number(0);
        enc.write(Terminal::PParameterOfLevel);
    } else {
        enc.write(Terminal::FpFunctionParam);
    }
    if (cv.has(cv_restrict))
        enc.write(Terminal::RRestrictQualifier);
    if (cv.has(cv_volatile))
        enc.write(Terminal::VVolatileQualifier);
    if (cv.has(cv_const))
        enc.write(Terminal::KConstQualifier);
    if (position > 1)
        enc.number(position - 2);
    enc.write(Terminal::Underscore);
}

/*
 * [abi:mangle.function-param]:
 *
 *     <function-param> ::= fL <L-1 non-negative number> p <top-level CV-qualifiers> _
 *
 * L the function prototype scopes entered since the parameter's own, less
 * one in a return type ([impl.clang]: in a parameter's type of the function
 * itself, decltype(x), L is 1: fL0p; in its return type, 0: fp)
 */
void ItaniumMangler::referenced_function_param(uint32_t position)
{
    uint32_t level = function_type_depth;
    if (level && in_result_type)
        level--;
    if (!level) {
        function_param(position);
        return;
    }
    enc.write(Terminal::FLOuterFunctionParam);
    enc.number(level - 1);
    enc.write(Terminal::PParameterOfLevel);
    if (position > 1)
        enc.number(position - 2);
    enc.write(Terminal::Underscore);
}

/* [abi:expressions] <expression> ::= sZ <template-param>, sizeof... of a
   parameter pack */
void ItaniumMangler::sizeof_pack(uint64_t position)
{
    enc.write(Terminal::SZSizeofPack);
    template_param(position);
}

} // namespace cplusplus
