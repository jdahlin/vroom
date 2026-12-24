/*
 * mangling/compression.cpp: [abi:mangling-compression], the builder's
 * side: which earlier component a type or a prefix is the same candidate
 * as, and the abbreviations of ::std's classes; the encoder keeps the
 * candidates and writes <substitution>.
 */
#include "mangling-internal.h"

namespace cplusplus
{

/* whether t is ::std::NAME<char> (NAME of length n: char_traits,
   allocator), outside an inline namespace */
bool ItaniumMangler::is_std_class_of_char(QualifiedType t, const char *name,
                                          size_t n) const
{
    const struct Type &r = record(t);
    if (t.cv() || r.kind != Type::Kind::ClassType)
        return false;
    EntityIndex c = r.entity;
    const Entity &x = analysis.entity_table[c];
    if (!x.instantiation || !x.name || !is_std(x.enclosing) ||
        in_inline_namespace(analysis.declared_of(c)))
        return false;
    size_t length = 0;
    const char *identifier = spelling(x.name, &length);
    if (length != n || memcmp(identifier, name, n) ||
        analysis.specialization_argument_count(analysis.declared_of(c)) != 1 ||
        analysis.specialization_pack(analysis.declared_of(c), 0))
        return false;
    QualifiedType a =
        analysis.specialization_argument(analysis.declared_of(c), 0);
    const struct Type &ar = record(a);
    return !a.cv() && ar.kind == Type::Kind::Fundamental &&
           ar.fundamental == FundamentalType::Char;
}

/* [abi:mangling-compression]'s abbreviation of class c, a specialization
   of ::std (no inline namespace) as a whole: Ss, Si, So or Sd; end for
   another */
Terminal ItaniumMangler::std_substitution(EntityIndex c) const
{
    const Entity &x = analysis.entity_table[c];
    if (!is_class_entity(c) || !x.instantiation || !x.name ||
        !is_std(x.enclosing) || in_inline_namespace(analysis.declared_of(c)))
        return Terminal::EEnd;
    size_t length = 0;
    const char *identifier = spelling(x.name, &length);
    static const struct {
        const char *name;
        uint32_t arguments;
        Terminal code;
    } whole[] = {
        {.name = "basic_string", .arguments = 3, .code = Terminal::SsStdString},
        {.name = "basic_istream",
         .arguments = 2,
         .code = Terminal::SiStdIstream},
        {.name = "basic_ostream",
         .arguments = 2,
         .code = Terminal::SoStdOstream},
        {.name = "basic_iostream",
         .arguments = 2,
         .code = Terminal::SdStdIostream},
    };
    for (const auto &w : whole) {
        if (length != strlen(w.name) || memcmp(identifier, w.name, length) ||
            analysis.specialization_argument_count(analysis.declared_of(c)) !=
                w.arguments)
            continue;
        for (uint32_t i = 0; i < w.arguments; i++)
            if (analysis.specialization_pack(analysis.declared_of(c), i))
                return Terminal::EEnd;
        QualifiedType first =
            analysis.specialization_argument(analysis.declared_of(c), 0);
        const struct Type &fr = record(first);
        if (first.cv() || fr.kind != Type::Kind::Fundamental ||
            fr.fundamental != FundamentalType::Char ||
            !is_std_class_of_char(
                analysis.specialization_argument(analysis.declared_of(c), 1),
                "char_traits", 11) ||
            (w.arguments == 3 &&
             !is_std_class_of_char(
                 analysis.specialization_argument(analysis.declared_of(c), 2),
                 "allocator", 9)))
            return Terminal::EEnd;
        return w.code;
    }
    return Terminal::EEnd;
}

/* [impl.clang] the template whose requires-clause makes t a candidate of its
   own there: none for a type of no template parameter, nor for a pointer or
   reference to the outermost template's, T_ as in the function's type; one
   to an enclosing template's between them (TL0__) is apart from the own
   template's of the same position */
EntityIndex ItaniumMangler::level_of_type(QualifiedType t) const
{
    if (!leveled_template || !analysis.type_depends_on_template_parameter(t))
        return 0;
    while (record(t).kind == Type::Kind::Pointer ||
           record(t).kind == Type::Kind::LvalueReference ||
           record(t).kind == Type::Kind::RvalueReference)
        t = record(t).operand;
    for (const auto &outer : analysis.outer_parameters)
        if (record(t).kind == Type::Kind::TemplateParameter &&
            analysis.index_of(outer.stand_in) == record(t).entity) {
            if (analysis.enclosing_parameter_level(
                    analysis.template_name_of(leveled_template),
                    analysis.declared_of(outer.parameter)))
                return record(t).entity;
            return 0;
        }
    return leveled_template;
}

/*
 * [abi:mangling-compression]:
 *
 *     <substitution> ::= S <seq-id> _
 *                    ::= S_
 *
 * The first candidate is S_, the (n+2)-th S <n in base 36> _.
 * A member function type is a distinct candidate for each owning class,
 * even when its <function-type> text matches another function type.
 */
bool ItaniumMangler::substitution(QualifiedType t, EntityIndex member_class)
{
    for (size_t i = 0; i < enc.candidate_count(); i++)
        if (!enc.candidate_at(i).scope &&
            enc.candidate_at(i).member_class == member_class &&
            enc.candidate_at(i).level_of == level_of_type(t) &&
            ((!enc.candidate_at(i).expansion &&
              same_candidate(enc.candidate_at(i).type, t)) ||
             (enc.candidate_at(i).expansion && !t.cv() &&
              record(t).kind == Type::Kind::PackExpansion &&
              same_candidate(enc.candidate_at(i).type, record(t).operand)))) {
            enc.substitution(i);
            return true;
        }
    return false;
}

/* [impl.clang] whether a and b are one candidate: the same type, or made
   the same way of template parameters at the same positions (clang keys a
   template parameter by its position: a function template's T_ in a
   <local-name>'s encoding and the T_ of the function encoded after it are
   one candidate) */
bool ItaniumMangler::same_candidate(QualifiedType a, QualifiedType b) const
{
    for (;;) {
        if (a == b)
            return true;
        const struct Type &x = record(a);
        const struct Type &y = record(b);
        if (a.cv() != b.cv() || x.kind != y.kind)
            return false;
        switch (x.kind) {
        case Type::Kind::TemplateParameter:
            /* (the stand-in for a substituted pack is at no position) */
            if (a.unqualified() == analysis.substituted_pack_type ||
                b.unqualified() == analysis.substituted_pack_type)
                return false;
            /* (a pack and a non-pack of one position are two types:
               a generic lambda's auto... T_ and the T_ of the function
               template that takes the closure) */
            return analysis.entity_table[x.entity].value ==
                       analysis.entity_table[y.entity].value &&
                   analysis.template_parameter_pack(
                       analysis.declared_of(x.entity)) ==
                       analysis.template_parameter_pack(
                           analysis.declared_of(y.entity));
        case Type::Kind::Pointer:
        case Type::Kind::LvalueReference:
        case Type::Kind::RvalueReference:
        case Type::Kind::PackExpansion:
            a = x.operand;
            b = y.operand;
            continue;
        default:
            return false;
        }
    }
}

/* a namespace seen as a prefix before */
bool ItaniumMangler::substitution(sema::Declared scope)
{
    return substitution_of_scope(scope);
}

/* (the builtin template's candidate has no entity: a scope of its own) */
bool ItaniumMangler::substitution_of_scope(EntityIndex scope)
{
    size_t i = candidate_at_scope(scope);
    if (i == no_candidate)
        return false;
    enc.substitution(i);
    return true;
}

/* the candidate a namespace or template seen as a prefix before is;
   no_candidate for one not seen.  A template template-parameter named by its
   level (TL0__) is that candidate only inside its constraint */
size_t ItaniumMangler::candidate_of(sema::Declared scope) const
{
    return candidate_at_scope(scope);
}

size_t ItaniumMangler::candidate_at_scope(EntityIndex scope) const
{
    for (size_t i = 0; i < enc.candidate_count(); i++)
        if (enc.candidate_at(i).scope == scope &&
            !enc.candidate_at(i).pattern &&
            (!enc.candidate_at(i).level_of ||
             enc.candidate_at(i).level_of == leveled_template))
            return i;
    return no_candidate;
}

} // namespace cplusplus
