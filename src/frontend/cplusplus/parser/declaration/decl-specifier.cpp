/*
 * decl-specifier.cpp: [dcl.spec] Specifiers, with [dcl.stc], [dcl.fct.spec],
 * [dcl.typedef], [dcl.constexpr], [dcl.constinit], [dcl.inline] (each a
 * keyword) and [dcl.type] with [dcl.type.simple], [dcl.type.elab],
 * [dcl.type.decltype], [dcl.spec.auto]: the type-specifiers.
 *
 *     decl-specifier:
 *         storage-class-specifier
 *         defining-type-specifier
 *         function-specifier
 *         friend
 *         typedef
 *         constexpr
 *         consteval
 *         constinit
 *         inline
 *
 *     decl-specifier-seq:
 *         decl-specifier attribute-specifier-seq_opt
 *         decl-specifier decl-specifier-seq
 */
module;

#include <stddef.h>
#include <stdint.h>

module cplusplus;

import :internal;

extern "C++" {

namespace cplusplus
{
namespace
{

/*
 * The name at tokens[ahead ...]: ::_opt (name ::)* name, where a name is an
 * identifier or a simple-template-id (template_opt after a '::'), looked
 * up as [basic.lookup.unqual] and [basic.lookup.qual] say.  *length is how
 * many tokens it has.  A name after a class's nested-name-specifier is
 * looked up in the class when the parser knows its members
 * ([class.qual]/1); after a type that depends on a template parameter it
 * is a member of an unknown specialization ([temp.dep.type]/6); after any
 * other type it is unknown.
 *
 * A name followed by < is a template-id when [temp.names]/2 says it names a
 * template (names_template): its template-argument-list is skipped by its
 * brackets, not parsed.  [temp.names]/4: a < after a member of an unknown
 * specialization begins a template-argument-list only after the keyword
 * template.  With template_ids, a < after any other name makes the name
 * unknown (a declaration's caller cannot tell a type from what follows).
 */
/* [temp.dep.type]/1: whether a template-argument-list, the tokens from
   first to end (its '<' and '>' included), names a template parameter or
   a dependent name: the specialization is then dependent, and so are the
   members it has ([temp.res]/4: not types without typename) */
static bool arguments_dependent(Parser &p, unsigned first, unsigned end)
{
    for (unsigned i = first + 1; i + 1 < end; i++) {
        if (!p.at_identifier(i) ||
            p.at(PreprocessingOpOrPunc::ColonColon, i - 1))
            continue;
        ScopeIndex found = 0;
        bool found_dependent = false;
        p.names.lookup_unqualified(p.tokens.identifier(p.position + i), found,
                                   found_dependent);
        if (found_dependent)
            return true;
    }
    return false;
}

/* whether the qualified name from ahead up to after stands where no
   expression could have it: a cv-qualifier before or after it, a
   declarator-id after it, or ptr-operators that no operand follows */
bool only_type_stands(Parser &p, unsigned ahead, unsigned after)
{
    TokenIndex first = p.position + ahead;
    if (first > 0) {
        StandardKeyword before = p.keyword_of(p.tokens[first - 1]);
        if (before == StandardKeyword::Const ||
            before == StandardKeyword::Volatile)
            return true;
    }
    if (p.at_identifier(after))
        return true;
    /* (the first parameter of a pointer to function's declarator,
       void (*)(N::type) or void (*p)(N::type) of a p declared nowhere:
       `(*)` and `(*p)` are no operands to call) */
    if (first.index() >= 5 &&
        is_operator(p.tokens[first - 1],
                    PreprocessingOpOrPunc::LeftParenthesis) &&
        is_operator(p.tokens[first - 2],
                    PreprocessingOpOrPunc::RightParenthesis)) {
        TokenIndex star = first - 3;
        if (p.tokens[star].kind == TokenKind::Identifier &&
            p.names.lookup_unqualified(p.tokens.identifier(star)) ==
                NameKind::NotDeclared)
            star = first - 4;
        if (is_operator(p.tokens[star], PreprocessingOpOrPunc::Star) &&
            is_operator(p.tokens[star - 1],
                        PreprocessingOpOrPunc::LeftParenthesis))
            return true;
    }
    unsigned end = after;
    while (p.at(PreprocessingOpOrPunc::Star, end) ||
           p.at(PreprocessingOpOrPunc::Ampersand, end) ||
           p.at(PreprocessingOpOrPunc::AmpersandAmpersand, end))
        end++;
    if (p.at(StandardKeyword::Const, end) ||
        p.at(StandardKeyword::Volatile, end))
        return true;
    /* (a name declared nowhere is no operand: the declarator-id) */
    if (end > after && p.at_identifier(end) &&
        !p.at(PreprocessingOpOrPunc::ColonColon, end + 1) &&
        p.names.lookup_unqualified(p.tokens.identifier(p.position + end)) ==
            NameKind::NotDeclared)
        return true;
    return end > after && (p.at(PreprocessingOpOrPunc::Greater, end) ||
                           p.at(PreprocessingOpOrPunc::GreaterGreater, end) ||
                           p.at(PreprocessingOpOrPunc::Comma, end) ||
                           p.at(PreprocessingOpOrPunc::RightParenthesis, end));
}

NameClass classify(Parser &p, unsigned ahead, unsigned *length,
                   bool template_ids, bool in_expression)
{
    unsigned i = ahead;
    ScopeIndex scope = p.names.current();
    bool qualified = false;
    if (p.at(PreprocessingOpOrPunc::ColonColon, i)) {
        scope = DeclaredNames::global_namespace;
        qualified = true;
        i++;
    }
    /* the class the nested-name-specifier so far names, whether the parser
       knows its members (its region is scope), and whether it is a
       dependent type */
    uint32_t class_name = 0;
    bool class_known = false, dependent = false;
    /* it names the specialization of a function, variable or concept
       template, which has no members, or has the arguments of a function
       ([temp.names]/2) */
    bool no_class = false;
    /* it is a member the parser finds nothing for of a class with a base it
       cannot look into, so a class, enumeration or namespace before :: */
    bool of_unknown_base = false;
    for (;;) {
        bool template_keyword = false;
        if (qualified && p.at(StandardKeyword::Template, i)) {
            template_keyword = true;
            i++;
        }
        if (!p.at_identifier(i)) {
            *length = i - ahead;
            if (p.at(PreprocessingOpOrPunc::Tilde, i) && class_name)
                return NameClass::Constructor;
            if (qualified && p.at(StandardKeyword::Operator, i))
                return NameClass::NotAType;
            if (qualified)
                return NameClass::Unknown;
            return NameClass::None;
        }
        uint32_t name = p.tokens.identifier(p.position + i);
        if (class_name) {
            /* [class.qual]/2: "the name is instead considered to name the
               constructor of class C" */
            *length = i + 1 - ahead;
            bool injected = name == class_name;
            /* (a typedef-name of the class before ::, B::A: A, looked up in
               the class, is its own injected-class-name) */
            if (!injected && class_known &&
                p.at(PreprocessingOpOrPunc::LeftParenthesis, i + 1)) {
                ScopeIndex own = {};
                bool own_dependent = false;
                NameKind k = p.lookup_qualified_or_specialization(
                    scope, name, own, own_dependent);
                /* (a class template's too, [temp.local]/1: CH::PH( after
                   using CH = PH<int>) */
                injected =
                    (k == NameKind::TypeName || k == NameKind::TemplateName) &&
                    own == scope && p.names.injected_class_name(scope, name);
            }
            if (injected &&
                (p.at(PreprocessingOpOrPunc::LeftParenthesis, i + 1) ||
                 p.at_attribute_specifier(i + 1)))
                return NameClass::Constructor;
            /* (X<T>::X<T>(int), an error the analysis reports) */
            const unsigned arguments = p.template_id_length(i + 1);
            if (injected && arguments &&
                p.at(PreprocessingOpOrPunc::LeftParenthesis, i + 1 + arguments))
                return NameClass::Constructor;
        }
        bool opaque = class_name && !class_known;
        ScopeIndex found = 0;
        NameKind kind = NameKind::NotDeclared;
        bool found_dependent = false;
        if (!opaque) {
            /* [basic.lookup.qual]/1: before a :: only namespaces, types
               and templates count */
            bool nested = p.at(PreprocessingOpOrPunc::ColonColon, i + 1);
            found_dependent = qualified && dependent;
            /* a member class of an explicit specialization
               (MT<d::Obj>::Y::Y, LLVM's dsymutil YamlDMO) */
            if (qualified && nested)
                kind = p.lookup_qualified_or_specialization(
                    scope, name, found, found_dependent, true);
            else if (qualified)
                kind = p.lookup_qualified_or_specialization(scope, name, found,
                                                            found_dependent);
            else if (nested)
                kind = p.names.lookup_unqualified_nested(name, found,
                                                         found_dependent);
            else
                kind = p.names.lookup_unqualified(name, found, found_dependent);
            /* [ext:gnu_library_builtins] a builtin function clang declares
               at its first use: a function's name, no type */
            if (!qualified && kind == NameKind::NotDeclared &&
                p.names_compiler_builtin(name))
                kind = NameKind::Function;
        }
        auto may_be_unknown_bases = [&] {
            return class_name && class_known &&
                   p.names.may_have_unknown_members(scope);
        };
        unsigned after = i + 1;
        bool arguments = false;
        /* a member of a type the parser cannot look into (or whose base is
           dependent, so lookup finds nothing in it) that is not dependent
           (an alias of a specialization), so written without template:
           [temp.names]/2 makes it a template-name when lookup finds a
           template, and a name that classes declare only as member class
           or alias templates is taken to be one, naming a type.  So is a
           name alone that lookup finds nowhere: a member of the class of the
           member function being defined, when the parser cannot look into
           that class (unless a call's, whose arguments may find it) */
        auto called = [&] {
            unsigned end = p.angle_group_end(after);
            return !end || p.at(PreprocessingOpOrPunc::LeftParenthesis, end);
        };
        bool member_type_template =
            (opaque || kind == NameKind::NotDeclared) && !dependent &&
            p.names.declared_only_as_member_type_template(name) &&
            (opaque || qualified ||
             (p.at(PreprocessingOpOrPunc::Less, after) && !called()));
        if (p.at(PreprocessingOpOrPunc::Less, after) &&
            ((opaque && template_keyword) || member_type_template ||
             (!opaque &&
              p.names_template(kind, qualified, template_keyword)))) {
            unsigned end = p.angle_group_end(after);
            if (!end) {
                *length = after - ahead;
                return NameClass::Unknown;
            }
            if (p.at(PreprocessingOpOrPunc::ColonColon, end) &&
                arguments_dependent(p, after, end))
                dependent = true;
            after = end;
            arguments = true;
        }
        if (p.at(PreprocessingOpOrPunc::ColonColon, after)) {
            if (opaque) {
                /* [temp.res]/4: "In a nested-name-specifier that
                   immediately contains a nested-name-specifier that depends
                   on a template parameter, the identifier or
                   simple-template-id is implicitly assumed to name a type" */
                /* (in the reading that takes an unknown name for a type,
                   [dcl.ambig.res]/2, the whole qualified name is the
                   name) */
                if (!dependent && !(member_type_template && arguments) &&
                    !of_unknown_base && !p.unknown_names_are_types) {
                    *length = after - ahead;
                    return NameClass::Unknown;
                }
                class_name = name;
            } else if (kind == NameKind::NamespaceName && !arguments) {
                scope = found;
                class_name = 0;
            } else if (kind == NameKind::TypeName ||
                       kind == NameKind::TemplateName) {
                class_name = name;
                /* [temp.local]/1: with arguments, the injected-class-name of
                   a specialization is its template's name */
                for (size_t s = p.specialization_regions.size();
                     arguments && s-- > 0;)
                    if (p.specialization_regions[s].region == found) {
                        found = p.specialization_regions[s].primary;
                        break;
                    }
                /* [temp.dep.type]/1: a typedef-name of the current
                   instantiation is dependent, but its members are known */
                class_known =
                    found &&
                    (p.names.kind_of(found) == ScopeKind::Class ||
                     p.names.kind_of(found) == ScopeKind::Enumeration) &&
                    (!found_dependent || p.names.encloses_current(found));
                if (class_known)
                    scope = found;
                dependent = dependent || (found_dependent && !class_known);
            } else if (kind == NameKind::NotDeclared &&
                       (template_keyword || (class_name && dependent) ||
                        (member_type_template && arguments) ||
                        may_be_unknown_bases() || p.unknown_names_are_types)) {
                /* [temp.dep.type]/6: a member the parser finds nothing for
                   in a dependent specialization is a member of an unknown
                   specialization, and so are its members */
                of_unknown_base = !dependent && may_be_unknown_bases();
                class_name = name;
                class_known = false;
            } else if (kind == NameKind::NotDeclared && !arguments &&
                       !qualified && p.names_dependent_base_member(name)) {
                class_name = name;
                class_known = false;
                dependent = true;
            } else if (arguments &&
                       (is_template_kind(kind) || kind == NameKind::Function)) {
                class_name = name;
                class_known = false;
                no_class = true;
            } else {
                *length = after - ahead;
                return NameClass::Unknown;
            }
            qualified = true;
            i = after + 1;
            continue;
        }
        *length = after - ahead;
        if (opaque) {
            if (member_type_template && arguments)
                return NameClass::Type;
            /* (an error whatever it is: a declaration's type where a
               declarator-id follows it) */
            if (no_class && p.at_identifier(after))
                return NameClass::Type;
            if (no_class)
                return NameClass::NotAType;
            if (of_unknown_base && only_type_stands(p, ahead, after))
                return NameClass::Type;
            if (!dependent && !of_unknown_base)
                return NameClass::Unknown;
            return NameClass::Dependent;
        }
        if (arguments) {
            if (member_type_template)
                return NameClass::Type;
            switch (kind) {
            case NameKind::TemplateName:
                return NameClass::Type;
            case NameKind::ConceptName:
                return NameClass::Concept;
            case NameKind::NotDeclared:
                /* [temp.res]/4: N<T>::template f<0>, which the parser finds
                   nothing for in the primary template, is no type without
                   typename */
                if (class_name && dependent && template_keyword)
                    return NameClass::Dependent;
                return NameClass::Unknown;
            default:
                return NameClass::NotAType;
            }
        }
        /* a variable's or an enumerator's name followed by < is no
           template-name ([temp.names]/2): (v < 2) is an expression */
        if (template_ids && p.at(PreprocessingOpOrPunc::Less, after) &&
            kind != NameKind::Other)
            return NameClass::Unknown;
        /* nested-name-specifier template identifier with no
           template-argument-list names a template, not a type: a template
           template argument's id-expression ([temp.arg.template]/1,
           [temp.names]/5) */
        if (template_keyword)
            return NameClass::NotAType;
        /* [temp.res]/6: "A qualified-id that refers to a member of an
           unknown specialization, that is not prefixed by typename, and
           that is not otherwise assumed to name a type (see above) denotes
           a non-type", whatever the primary template has */
        if (in_expression && class_name && dependent &&
            kind == NameKind::TypeName)
            return NameClass::Dependent;
        switch (kind) {
        case NameKind::TypeName:
        /* a class template's name alone: its injected-class-name in its
           scope ([temp.local]/1), or a placeholder for a deduced class type
           ([dcl.type.class.deduct]) */
        case NameKind::TemplateName:
            return NameClass::Type;
        case NameKind::ConceptName:
            return NameClass::Concept;
        case NameKind::NotDeclared:
            /* [temp.dep.type]/6: a member of a dependent specialization the
               parser finds nothing for (the primary template is incomplete,
               or the member is a base's) is a member of an unknown
               specialization: no type without typename ([temp.res]/4) */
            if (class_name && dependent)
                return NameClass::Dependent;
            /* [temp.res]/4 (as above): a member the parser finds nothing for
               in a specialization of a class template whose base is its
               parameter (template<class B> struct M : B) is the argument's:
               no type without typename.  M<A, I>::initialize(x); is a call,
               not a declaration */
            if (may_be_unknown_bases()) {
                /* nothing here is dependent, and a name where
                   only a type can stand (S::iterator it;, S::iterator *>,
                   const S::value_type) is one: the argument's base member,
                   for analysis to find */
                if (only_type_stands(p, ahead, after))
                    return NameClass::Type;
                return NameClass::Dependent;
            }
            return NameClass::Unknown;
        default:
            return NameClass::NotAType;
        }
    }
}

/* the decl-specifiers that are no type-specifiers: storage-class-specifier
   ([dcl.stc]), function-specifier ([dcl.fct.spec]: virtual,
   explicit-specifier) and the keywords of [dcl.spec]/1 (friend among them) */
bool is_non_type_decl_specifier(StandardKeyword k)
{
    switch (k) {
    case StandardKeyword::Static:
    case StandardKeyword::ThreadLocal:
    case StandardKeyword::Extern:
    case StandardKeyword::Mutable:
    case StandardKeyword::Register:
    case StandardKeyword::Typedef:
    case StandardKeyword::Constexpr:
    case StandardKeyword::Consteval:
    case StandardKeyword::Constinit:
    case StandardKeyword::Inline:
    case StandardKeyword::Friend:
    case StandardKeyword::Virtual:
    case StandardKeyword::Explicit:
        return true;
    default:
        return false;
    }
}

/*
 * [dcl.type]/2: "As a general rule, at most one defining-type-specifier is
 * allowed in the complete decl-specifier-seq of a declaration or in a
 * defining-type-specifier-seq, and at most one type-specifier is allowed in
 * a type-specifier-seq. The only exceptions to this rule are the
 * following:
 *   - const can be combined with any type specifier except itself.
 *   - volatile can be combined with any type specifier except itself.
 *   - signed or unsigned can be combined with char, long, short, or int.
 *   - short or long can be combined with int.
 *   - long can be combined with double.
 *   - long can be combined with long."
 */
struct TypeSpecifierCount {
    unsigned const_ = 0, volatile_ = 0, short_ = 0, long_ = 0;
    bool signed_ = false, unsigned_ = false;
    /* char, int, double, and every other defining-type-specifier */
    unsigned char_ = 0, int_ = 0, double_ = 0, other = 0;

    /* [ext:gnu_int128]: __int128, with signed or unsigned only */
    unsigned int128 = 0;
    /* [ext:gnu_float128]: __float128, alone */
    unsigned float128 = 0;
    /* [ext:clang_bit_int]: _BitInt(N), with signed or unsigned only (it is
       also counted in other) */
    unsigned bit_int = 0;

    bool has_sign() const
    {
        return signed_ || unsigned_;
    }
    unsigned base() const
    {
        return char_ + int_ + double_ + other + int128 + float128;
    }

    /* adds the specifier: false if the sequence now breaks the rule */
    bool add(StandardKeyword k, ExtensionKeyword ext)
    {
        /* [ext:gnu_complex]: a modifier, which analysis checks */
        if (ext == ExtensionKeyword::Complex)
            return true;
        if (ext == ExtensionKeyword::Float128) {
            float128++;
            return float128 == 1 && !char_ && !int_ && !double_ && !other &&
                   !short_ && !long_ && !has_sign() && !int128;
        }
        /* [ext:microsoft_type_keywords] long long */
        if (ext == ExtensionKeyword::Int64)
            return add(StandardKeyword::Long, ExtensionKeyword::None) &&
                   add(StandardKeyword::Long, ExtensionKeyword::None);
        if (ext == ExtensionKeyword::Int128) {
            int128++;
            return int128 == 1 && !char_ && !int_ && !double_ && !other &&
                   !short_ && !long_ && !float128;
        }
        if (ext == ExtensionKeyword::BitInt) {
            bit_int++;
            other++;
            return base() == 1 && !short_ && !long_;
        }
        switch (k) {
        case StandardKeyword::Const:
            const_++;
            return true;
        case StandardKeyword::Volatile:
            volatile_++;
            return true;
        /* [impl.clang]: a repeated one is clang's warning, the
           analysis's to give */
        case StandardKeyword::Signed:
            signed_ = true;
            break;
        case StandardKeyword::Unsigned:
            unsigned_ = true;
            break;
        case StandardKeyword::Short:
            short_ = 1;
            break;
        case StandardKeyword::Long:
            long_++;
            break;
        case StandardKeyword::Char:
            char_++;
            break;
        case StandardKeyword::Int:
            int_++;
            break;
        case StandardKeyword::Double:
            double_++;
            break;
        default:
            other++;
            break;
        }
        if (base() > 1 || (signed_ && unsigned_) || long_ > 2 ||
            (short_ && long_))
            return false;
        if (has_sign() && (double_ || other > bit_int || float128))
            return false;
        if ((short_ || long_) && (char_ || other || int128 || float128))
            return false;
        if (short_ && double_)
            return false;
        if (double_ && long_ > 1)
            return false;
        return true;
    }
};
} // namespace

bool is_simple_type_keyword(StandardKeyword k)
{
    switch (k) {
    case StandardKeyword::Char:
    case StandardKeyword::Char8T:
    case StandardKeyword::Char16T:
    case StandardKeyword::Char32T:
    case StandardKeyword::WcharT:
    case StandardKeyword::Bool:
    case StandardKeyword::Short:
    case StandardKeyword::Int:
    case StandardKeyword::Long:
    case StandardKeyword::Signed:
    case StandardKeyword::Unsigned:
    case StandardKeyword::Float:
    case StandardKeyword::Double:
    case StandardKeyword::Void:
        return true;
    default:
        return false;
    }
}

NameClass Parser::classify_name(unsigned ahead, unsigned *length,
                                bool template_ids, bool in_expression)
{
    /* OPTIMIZATION: most names are one identifier, neither qualified nor
       followed by template arguments, that is declared */
    if (at_identifier(ahead) &&
        !at(PreprocessingOpOrPunc::ColonColon, ahead + 1) &&
        !at(PreprocessingOpOrPunc::Less, ahead + 1)) {
        NameKind kind =
            names.lookup_unqualified(tokens.identifier(position + ahead));
        *length = 1;
        if (kind == NameKind::TypeName || kind == NameKind::TemplateName)
            return NameClass::Type;
        if (kind == NameKind::ConceptName)
            return NameClass::Concept;
        if (kind != NameKind::NotDeclared)
            return NameClass::NotAType;
    }
    return classify(*this, ahead, length, template_ids, in_expression);
}

/* whether a decl-specifier-seq starts at the current token (for
   [dcl.ambig.res]: whether a parameter-declaration-clause could start) */
bool Parser::at_decl_specifier(bool unknown_names)
{
    StandardKeyword k = keyword_of(peek());
    if (is_simple_type_keyword(k) || is_non_type_decl_specifier(k))
        return true;
    switch (k) {
    case StandardKeyword::Const:
    case StandardKeyword::Volatile:
    case StandardKeyword::Auto:
    case StandardKeyword::Decltype:
    case StandardKeyword::Class:
    case StandardKeyword::Struct:
    case StandardKeyword::Union:
    case StandardKeyword::Enum:
    case StandardKeyword::Typename:
        return true;
    case StandardKeyword::Extension:
        /* a keyword that is a literal (__null) is an operand, and so is
           one that only an expression begins (__builtin_offsetof) */
        return peek().literal == LiteralKind::None &&
               !at_expression_extension_keyword();
    default:
        break;
    }
    unsigned length = 0;
    NameClass c = classify_name(0, &length);
    /* a type-constraint before auto: a placeholder-type-specifier */
    if (c == NameClass::Concept)
        return at(StandardKeyword::Auto, length) ||
               at(StandardKeyword::Decltype, length);
    return c == NameClass::Type || (unknown_names && c == NameClass::Unknown);
}

/* whether the token at `ahead` can follow a declarator-id */
bool Parser::ends_declarator_id(unsigned ahead)
{
    return at(PreprocessingOpOrPunc::Equal, ahead) ||
           at(PreprocessingOpOrPunc::Semicolon, ahead) ||
           at(PreprocessingOpOrPunc::Comma, ahead) ||
           at(PreprocessingOpOrPunc::LeftParenthesis, ahead) ||
           at(PreprocessingOpOrPunc::RightParenthesis, ahead) ||
           at(PreprocessingOpOrPunc::LeftBracket, ahead) ||
           at(PreprocessingOpOrPunc::Colon, ahead);
}

/*
 * decl-specifier-seq, or with type_specifiers_only a
 * defining-type-specifier-seq ([dcl.type]/1):
 *
 *     defining-type-specifier-seq:
 *       defining-type-specifier attribute-specifier-seq_opt
 *       defining-type-specifier defining-type-specifier-seq
 *
 *     defining-type-specifier:
 *         type-specifier
 *         class-specifier
 *         enum-specifier
 *
 *     type-specifier:
 *       simple-type-specifier
 *       elaborated-type-specifier
 *       typename-specifier
 *       cv-qualifier
 *
 * [dcl.spec]/3: "If a type-name is encountered while parsing a
 * decl-specifier-seq, it is interpreted as part of the decl-specifier-seq
 * if and only if there is no previous defining-type-specifier other than a
 * cv-qualifier in the decl-specifier-seq."  Which combinations of
 * specifiers are allowed ([dcl.type]/2, [dcl.spec]/2) is a semantic rule,
 * not checked here.  Nothing (0, no failure) when there is no specifier.
 */
NodeIndex Parser::decl_specifier_seq(DeclSpecifierFacts &facts,
                                     bool type_specifiers_only)
{
    size_t mark = begin_node();
    TokenIndex first = position;
    TypeSpecifierCount count;
    TokenIndex other_specifier = 0;
    /* the position just after a lone signed or unsigned, 0 otherwise */
    TokenIndex sign_only_end = 0;
    bool has_other_specifier = false, has_auto = false;
    /* C++03's storage-class-specifier auto seen ([diff.cpp03.dcl.dcl]/1) */
    bool storage_auto = false;
    /* explicit seen: only a constructor or conversion function has it
       ([dcl.fct.spec]/4) */
    bool explicit_seen = false;
    uint64_t dependent_before = names.dependent_found;
    /* the tokens that SyntaxFact::Plain allows, and whether const
       and volatile are among them */
    size_t plain = 0;
    bool has_const = false, has_volatile = false;
    for (;;) {
        /* OPTIMIZATION: a name begins none of the attributes and extensions
           that the first tests are for */
        bool at_name = peek().kind == TokenKind::Identifier;
        /* [ext.gnu] GCC manual 6.39: "An attribute specifier list may
           appear immediately before a declarator ... and among the
           declaration specifiers"; not a specifier of its own */
        if (!at_name && at_gnu_attribute()) {
            gnu_attribute_specifier();
            if (failed())
                return 0;
            continue;
        }
        if (!at_name && (position != first || facts.leading_attributes) &&
            !facts.has_defining_type_specifier &&
            at_ignored_attributes_before_name()) {
            attribute_specifier_seq(true);
            if (failed())
                return 0;
            continue;
        }
        /* (an extension's keyword is looked up once for the tests below) */
        ExtensionKeyword extension = extension_keyword_of(peek());
        /* [ext:gnu_restrict] a cv-qualifier ([dcl.decl]) */
        if (extension != ExtensionKeyword::None &&
            (accept(ExtensionKeyword::Restrict) ||
             accept(ExtensionKeyword::Unaligned) ||
             accept(ExtensionKeyword::Nullability)))
            continue;
        /* [ext:clang_ptrauth_qualifier] */
        if (!at_name && at_ptrauth_qualifier()) {
            clang_ptrauth_qualifier();
            if (failed())
                return 0;
            continue;
        }
        /* [ext:clang_c11_thread_local]
         *     storage-class-specifier:
         *         _Thread_local
         * [ext:gnu_thread_local]
         *     storage-class-specifier:
         *         __thread
         * [ext:clang_c11_noreturn]
         *     function-specifier:
         *         _Noreturn
         */
        if (!type_specifiers_only &&
            (extension == ExtensionKeyword::C11ThreadLocal ||
             extension == ExtensionKeyword::C11Noreturn)) {
            other_specifier = position;
            has_other_specifier = true;
            add_token();
            continue;
        }
        StandardKeyword k = keyword_of(peek());
        TokenIndex specifier = position;
        /* before C++11 auto is a storage-class-specifier
           ([diff.cpp03.dcl.dcl]/1), so a type-name may follow it */
        bool storage_class_auto =
            k == StandardKeyword::Auto &&
            !tokens.files.behavior.has(LanguageFeature::AutoTypeSpecifier);
        bool type_specifier =
            !is_non_type_decl_specifier(k) && !storage_class_auto;
        if (storage_class_auto) {
            /* where only type-specifiers can be, auto is C++11's
               placeholder: [ext.clang] clang's extension of C++03, P9 */
            if (type_specifiers_only || facts.type_specifier_seq)
                return beyond_this_step();
            storage_auto = true;
            add_token();
        } else if (is_non_type_decl_specifier(k)) {
            if (type_specifiers_only)
                break;
            if (k == StandardKeyword::Typedef) {
                facts.typedef_ = true;
                facts.typedef_at = position;
            } else {
                other_specifier = position;
                has_other_specifier = true;
                if (k == StandardKeyword::Friend) {
                    facts.friend_ = true;
                    facts.friend_at = position;
                }
                if (k == StandardKeyword::Static)
                    facts.static_ = true;
            }
            /* [dcl.typedef]/1: "The typedef specifier shall not be
               combined in a decl-specifier-seq with any other kind of
               specifier except a defining-type-specifier" */
            if (facts.typedef_ && has_other_specifier) {
                TokenIndex at = position;
                if (k != StandardKeyword::Typedef)
                    at = other_specifier;
                return violates("typedef combined only with "
                                "defining-type-specifiers",
                                "dcl.typedef", at);
            }
            /* (before C++20, explicit (C)(int) is the constructor's
               declarator in parentheses) */
            bool parenthesized_name =
                k == StandardKeyword::Explicit && facts.constructor_name &&
                !tokens.files.behavior.has(
                    LanguageFeature::ConditionalExplicit) &&
                at(PreprocessingOpOrPunc::LeftParenthesis, 1) &&
                at_identifier(2) &&
                tokens.identifier(position + 2) == facts.constructor_name &&
                at(PreprocessingOpOrPunc::RightParenthesis, 3) &&
                at(PreprocessingOpOrPunc::LeftParenthesis, 4);
            if (k == StandardKeyword::Explicit && !parenthesized_name &&
                at(PreprocessingOpOrPunc::LeftParenthesis, 1)) {
                explicit_specifier();
                if (failed())
                    return 0;
            } else {
                add_token();
            }
        } else if (k == StandardKeyword::Const ||
                   k == StandardKeyword::Volatile) {
            bool &seen = k == StandardKeyword::Const ? has_const : has_volatile;
            if (!seen)
                plain++;
            seen = true;
            add_token();
        } else if (is_simple_type_keyword(k)) {
            plain++;
            bool alone = !facts.has_defining_type_specifier &&
                         (k == StandardKeyword::Signed ||
                          k == StandardKeyword::Unsigned);
            add_token();
            sign_only_end = position;
            if (!alone)
                sign_only_end = 0;
            facts.has_defining_type_specifier = true;
        } else if (k == StandardKeyword::Auto) {
            /* placeholder-type-specifier: type-constraint_opt auto; the
               type-constraint is P7's */
            if (spelled("__auto_type")) {
                if (type_specifiers_only)
                    return auto_type_misplaced(position);
                facts.auto_type = position;
            }
            add_token();
            facts.has_defining_type_specifier = true;
            facts.placeholder = true;
        } else if (k == StandardKeyword::Decltype) {
            /* decltype-specifier :: is a nested-name-specifier
               ([expr.prim.id.qual]): of a declarator's ptr-operator, or of
               a type-name that is a class's member (P5); decltype(auto) is
               no decltype-specifier: what follows it is a declarator */
            if (!at(StandardKeyword::Auto, 2) &&
                at(PreprocessingOpOrPunc::ColonColon, group_end(1))) {
                if (facts.has_defining_type_specifier)
                    break;
                /* decltype-specifier :: type-name: no declarator-id is
                   qualified by a decltype-specifier ([dcl.meaning]
                   /1), so the name is a type's */
                simple_type_specifier_with_name();
            } else {
                NodeIndex made = decltype_specifier();
                if (tree[made].kind == SyntaxKind::PlaceholderTypeSpecifier)
                    facts.placeholder = true;
            }
            if (failed())
                return 0;
            facts.has_defining_type_specifier = true;
        } else if (k == StandardKeyword::Enum) {
            enum_specifier_or_elaborated(facts);
            if (failed())
                return 0;
            facts.has_defining_type_specifier = true;
        } else if (k == StandardKeyword::Class ||
                   k == StandardKeyword::Struct ||
                   k == StandardKeyword::Union) {
            elaborated_or_class_specifier(facts);
            if (failed())
                return 0;
            facts.has_defining_type_specifier = true;
        } else if (k == StandardKeyword::Typename &&
                   !at(PreprocessingOpOrPunc::Ellipsis, 1)) {
            if (facts.has_defining_type_specifier)
                break;
            last_type_region = 0;
            typename_specifier();
            if (failed())
                return 0;
            facts.type_region = last_type_region;
            facts.has_defining_type_specifier = true;
        } else if (extension == ExtensionKeyword::TypeTransformation) {
            /* [ext.clang] a simple-type-specifier */
            if (facts.has_defining_type_specifier)
                break;
            clang_type_transformation();
            if (failed())
                return 0;
            facts.has_defining_type_specifier = true;
        } else if (extension == ExtensionKeyword::Atomic &&
                   !at(PreprocessingOpOrPunc::LeftParenthesis, 1)) {
            /* [ext:clang_atomic] C's atomic type qualifier, not a
               defining-type-specifier */
            add_token();
            facts.count++;
            continue;
        } else if (extension == ExtensionKeyword::Atomic ||
                   extension == ExtensionKeyword::BitInt) {
            /* [ext:clang_atomic], [ext:clang_bit_int] a
               simple-type-specifier; signed or unsigned _BitInt(N) is one
               ([ext:clang_bit_int]) */
            bool signed_bit_int = at(ExtensionKeyword::BitInt) &&
                                  sign_only_end && sign_only_end == position;
            if (facts.has_defining_type_specifier && !signed_bit_int)
                break;
            if (at(ExtensionKeyword::Atomic))
                clang_atomic_type_specifier();
            else
                clang_bit_int_type_specifier();
            if (failed())
                return 0;
            facts.has_defining_type_specifier = true;
        } else if (extension == ExtensionKeyword::Typeof) {
            /* [ext:gnu_typeof] a simple-type-specifier */
            if (facts.has_defining_type_specifier)
                break;
            gnu_typeof_specifier();
            if (failed())
                return 0;
            facts.has_defining_type_specifier = true;
        } else if (extension == ExtensionKeyword::Int128 ||
                   extension == ExtensionKeyword::Int64) {
            /* [ext:gnu_int128], [ext:microsoft_type_keywords] a simple-type-specifier */
            add_token();
            facts.has_defining_type_specifier = true;
        } else if (extension == ExtensionKeyword::Float128 ||
                   extension == ExtensionKeyword::Float16 ||
                   extension == ExtensionKeyword::Bfloat16 ||
                   extension == ExtensionKeyword::Fp16) {
            /* [ext:gnu_float128], [ext:clang_float16] a simple-type-specifier */
            add_token();
            facts.has_defining_type_specifier = true;
        } else if (extension == ExtensionKeyword::Complex) {
            /* [ext:gnu_complex] a modifier of float and double, as signed
               is of int; what it combines with is analysis's */
            add_token();
        } else if (k == StandardKeyword::Extension &&
                   peek().literal == LiteralKind::None &&
                   !at_expression_extension_keyword()) {
            /* an extension's keyword (P9); one that is a literal, __null,
               is an operand, no decl-specifier */
            return beyond_this_step();
        } else if (at_identifier() || at(PreprocessingOpOrPunc::ColonColon)) {
            if (facts.has_defining_type_specifier)
                break; /* [dcl.spec]/3 */
            /* [class.ctor]/1: "In a constructor declaration, each
               decl-specifier in the optional decl-specifier-seq shall be
               friend, inline, constexpr, or an explicit-specifier", and
               its declarator-id is the injected-class-name */
            if (facts.constructor_name && at_identifier() &&
                tokens.identifier(position) == facts.constructor_name &&
                (constructor_parameters_follow(1) ||
                 /* (with explicit, its ( opens a constructor's parameters
                    whatever they name: [impl.clang] an unknown type in
                    them is the parameter's error) */
                 (explicit_seen &&
                  at(PreprocessingOpOrPunc::LeftParenthesis, 1)) ||
                 (!facts.friend_ && template_id_length(1) &&
                  constructor_parameters_follow(1 + template_id_length(1)))))
                break;
            unsigned length = 0;
            NameClass c = classify_name(0, &length);
            /* [impl.clang] before C++11: a class template's name alone is no
               type, so in `auto less` it is the declarator-id and auto is
               C++11's placeholder */
            bool declares_template_name =
                storage_auto && length == 1 &&
                names.lookup_unqualified(tokens.identifier(position)) ==
                    NameKind::TemplateName;
            if (pack_index_follows() &&
                (c == NameClass::Type || c == NameClass::Unknown)) {
                /* [ext:clang_pack_indexing] a simple-type-specifier */
                clang_pack_index(SyntaxKind::ClangPackIndexSpecifier);
                if (failed())
                    return 0;
                /* [impl.clang] a template-argument-list after it (P3670's
                   TT...[0]<int>, C++2d) is not taken: "expected member
                   name or ';' after declaration specifiers" */
                if (at(PreprocessingOpOrPunc::Less))
                    return violates_whatever_the_names(
                        "a declarator after a pack-index-specifier",
                        "ext.clang", position);
                facts.has_defining_type_specifier = true;
            } else if (c == NameClass::Concept &&
                       (at(StandardKeyword::Auto, length) ||
                        at(StandardKeyword::Decltype, length))) {
                /* placeholder-type-specifier: type-constraint auto,
                   type-constraint decltype(auto) ([dcl.spec.auto]) */
                size_t placeholder_mark = begin_node();
                TokenIndex placeholder_first = position;
                type_constraint();
                if (failed())
                    return 0;
                if (at(StandardKeyword::Decltype)) {
                    decltype_specifier();
                    if (failed())
                        return 0;
                } else {
                    add_token();
                }
                finish_node(SyntaxKind::PlaceholderTypeSpecifier,
                            placeholder_mark, placeholder_first);
                facts.has_defining_type_specifier = true;
                facts.placeholder = true;
                k = StandardKeyword::Auto;
            } else if (!declares_template_name &&
                       (c == NameClass::Type ||
                        (c == NameClass::Dependent &&
                         facts.implicit_typename) ||
                        (c == NameClass::Unknown &&
                         (facts.alias_type_id ||
                          (facts.implicit_typename && length > 1) ||
                          /* (a qualified name and then an identifier: no
                            expression or declarator-id, so the type-name,
                            N::T x;, whose lookup is analysis's; or a
                            cv-qualifier, N::T const) */
                          (length > 1 &&
                           (at_identifier(length) ||
                            at(StandardKeyword::Const, length) ||
                            at(StandardKeyword::Volatile, length))) ||
                          (facts.count > 0 && length > 1 &&
                           (facts.type_specifier_seq ||
                            !at(PreprocessingOpOrPunc::LeftParenthesis,
                                length))) ||
                          (facts.of_parameter && length > 1 &&
                           (facts.after_parameter ||
                            operand_undeclared(length))) ||
                          (facts.type_specifier_seq && length > 1 &&
                           (at(PreprocessingOpOrPunc::Star, length) ||
                            at(PreprocessingOpOrPunc::Ampersand, length) ||
                            at(PreprocessingOpOrPunc::AmpersandAmpersand,
                               length)))) &&
                         !facts.has_defining_type_specifier &&
                         !at(PreprocessingOpOrPunc::Less, length) &&
                         !at(PreprocessingOpOrPunc::ColonColon, length)))) {
                last_type_region = 0;
                simple_type_specifier_with_name();
                if (failed())
                    return 0;
                facts.type_region = last_type_region;
                facts.has_defining_type_specifier = true;
                if (c == NameClass::Type && position == specifier + 1)
                    plain++;
            } else if (c == NameClass::Unknown && unknown_names_are_types &&
                       !at(PreprocessingOpOrPunc::Less, length) &&
                       !at(PreprocessingOpOrPunc::ColonColon, length)) {
                /* the reading in which the name is a type-name */
                for (unsigned i = 0; i < length; i++)
                    add_token();
                facts.has_defining_type_specifier = true;
            } else if (c == NameClass::Unknown) {
                /* [impl.clang] before C++11, auto and no type yet: a name
                   no lookup finds a type ends the decl-specifier-seq, its
                   declarator-id, and auto is C++11's placeholder (auto
                   x(ts...)) */
                if (storage_auto && !facts.has_defining_type_specifier &&
                    length == 1 &&
                    undeclared_for_certain(tokens.identifier(position), true))
                    break;
                /* (X::* with no type-specifier before it: a pointer to
                   member's ptr-operator, whatever X is, and a declarator
                   with no type, which only a constructor, destructor or
                   conversion function has, [dcl.type]/2 (clang: "a type
                   specifier is required for all declarations")) */
                bool member_pointer_follows =
                    (is_operator(tokens[position + length - 1],
                                 PreprocessingOpOrPunc::ColonColon) &&
                     at(PreprocessingOpOrPunc::Star, length)) ||
                    (at(PreprocessingOpOrPunc::ColonColon, length) &&
                     at(PreprocessingOpOrPunc::Star, length + 1));
                if (!facts.has_defining_type_specifier &&
                    member_pointer_follows)
                    return violates_whatever_the_names(
                        "a type-specifier before a pointer to member's "
                        "nested-name-specifier",
                        "dcl.type", position);
                /* (enum E : T { ... } with T undeclared: the analysis reports
                   T, and goes on with the enumerators) */
                if (facts.enum_base && !facts.has_defining_type_specifier &&
                    length == 1 && at_identifier() &&
                    (at(PreprocessingOpOrPunc::LeftBrace, 1) ||
                     at(PreprocessingOpOrPunc::Semicolon, 1)) &&
                    undeclared_for_certain(tokens.identifier(position), false,
                                           true)) {
                    add_token();
                    facts.has_defining_type_specifier = true;
                    facts.count++;
                    continue;
                }
                /* [impl.clang]: with -fms-compatibility, a dependent base's,
                   the analysis says */
                if ((facts.implicit_typename || facts.only_type) &&
                    facts.type_specifier_seq &&
                    !facts.has_defining_type_specifier && length == 1 &&
                    at_identifier() &&
                    names_dependent_base_member(tokens.identifier(position))) {
                    add_token();
                    facts.has_defining_type_specifier = true;
                    facts.count++;
                    continue;
                }
                /* a name the parser cannot classify where a type could be:
                   T x; with T undeclared is ill-formed, but the parser
                   cannot tell it from a type a later step declares */
                if (!facts.has_defining_type_specifier &&
                    (at_identifier(length) ||
                     at(PreprocessingOpOrPunc::Star, length) ||
                     at(PreprocessingOpOrPunc::Ampersand, length) ||
                     at(PreprocessingOpOrPunc::AmpersandAmpersand, length) ||
                     at(PreprocessingOpOrPunc::LeftParenthesis, length) ||
                     at(PreprocessingOpOrPunc::Less, length) ||
                     at(PreprocessingOpOrPunc::ColonColon, length) ||
                     at(StandardKeyword::Const, length) ||
                     at(StandardKeyword::Auto, length) ||
                     at(StandardKeyword::Decltype, length) ||
                     at_attribute_specifier(length) ||
                     at(PreprocessingOpOrPunc::Comma, length) ||
                     at(PreprocessingOpOrPunc::RightParenthesis, length) ||
                     at(PreprocessingOpOrPunc::Semicolon, length))) {
                    /* [dcl.type.simple]/2: a type-name is a name lookup
                       finds declared as a type; one declared nowhere is
                       clang's "unknown type name" */
                    /* [impl.clang]: `const n;` declares n, without a type
                       (the analysis says so) */
                    if (facts.count != 0 && length == 1 && at_identifier() &&
                        !facts.type_specifier_seq && !type_specifiers_only &&
                        ends_declarator_id(1) &&
                        undeclared_for_certain(tokens.identifier(position),
                                               false, true))
                        break;
                    /* (`T x`, `T *x`: the analysis reports T, and goes on
                       with what follows) */
                    if (length == 1 && at_identifier() &&
                        !facts.type_specifier_seq && !type_specifiers_only &&
                        (at_identifier(1) ||
                         at(PreprocessingOpOrPunc::Star, 1) ||
                         at(PreprocessingOpOrPunc::Ampersand, 1) ||
                         at(PreprocessingOpOrPunc::AmpersandAmpersand, 1)) &&
                        undeclared_for_certain(tokens.identifier(position),
                                               false, true)) {
                        add_token();
                        facts.has_defining_type_specifier = true;
                        facts.count++;
                        continue;
                    }
                    if ((length == 1 || at(PreprocessingOpOrPunc::Less, 1)) &&
                        at_identifier() &&
                        undeclared_for_certain(tokens.identifier(position),
                                               false, true))
                        return violates_whatever_the_names(
                            "a type-name that lookup finds declared, not "
                            "an undeclared name",
                            "basic.lookup.unqual", position);
                    /* [temp.names]/2: N::B<int> with N::B no template */
                    if (length > 1 && at(PreprocessingOpOrPunc::Less, length))
                        return no_template_named(position, length);
                    return beyond_this_step();
                }
                break;
            } else {
                break; /* a declarator-id, or a constructor's */
            }
        } else {
            break;
        }
        facts.count++;
        if (k == StandardKeyword::Explicit)
            explicit_seen = true;
        if (k == StandardKeyword::Auto && !storage_class_auto)
            has_auto = true;
        if (type_specifier &&
            !count.add(k, extension_keyword_of(tokens[specifier]))) {
            /* auto int x: C++03's storage-class-specifier auto
               ([diff.cpp03.dcl.dcl]/1), in a later edition [ext.clang]
               clang's extension: P9 */
            /* [impl.clang] it is an error at namespace scope ("illegal
               storage class on file-scoped variable") and for a member
               ("storage class specified for a member declaration"), as
               C++03's auto was only for an object of block scope or a
               parameter (C++03 [dcl.stc]/2) */
            ScopeKind in = names.kind_of(names.current());
            /* [impl.clang]: after another type-specifier it is one too */
            bool repeats = has_auto && k == StandardKeyword::Auto;
            if (repeats)
                return violates_whatever_the_names(
                    "at most one defining-type-specifier, not auto after "
                    "another",
                    "dcl.type", specifier);
            if (has_auto &&
                (in == ScopeKind::Namespace || in == ScopeKind::Class))
                return violates_whatever_the_names(
                    "the placeholder auto, not C++03's storage-class-"
                    "specifier auto, outside a block or parameter",
                    "dcl.spec.auto", specifier);
            if (has_auto) {
                has_auto = false;
                count = TypeSpecifierCount();
                count.add(k, extension_keyword_of(tokens[specifier]));
                continue;
            }
            return violates("at most one defining-type-specifier, except "
                            "the combinations [dcl.type]/2 lists",
                            "dcl.type", specifier);
        }
        /* decl-specifier attribute-specifier-seq_opt: the
           attribute-specifier-seq ends the sequence ([dcl.spec]/1: it
           "appertains to the type determined by the preceding
           decl-specifiers") */
        if (at_attribute_specifier() && !at_gnu_attribute() &&
            (facts.has_defining_type_specifier ||
             !at_ignored_attributes_before_name())) {
            attribute_specifier_seq(true);
            if (failed())
                return 0;
            facts.trailing_attributes = true;
            break;
        }
    }
    if (position == first)
        return 0;
    facts.dependent = names.dependent_found != dependent_before;
    /* [dcl.type.elab]/1: "An attribute-specifier-seq shall not appear in
       an elaborated-type-specifier unless the latter is the sole
       constituent of a declaration." */
    if (facts.elaborated_attributes &&
        (explicit_instantiation_ ||
         !(facts.count == 1 && !facts.trailing_attributes &&
           !type_specifiers_only && at(PreprocessingOpOrPunc::Semicolon))))
        return violates("an attribute-specifier-seq in an "
                        "elaborated-type-specifier only when it is the sole "
                        "constituent of a declaration",
                        "dcl.type.elab", facts.elaborated_attributes_at);
    SyntaxKind kind = SyntaxKind::DeclSpecifierSeq;
    if (type_specifiers_only)
        kind = SyntaxKind::DefiningTypeSpecifierSeq;
    if (facts.type_specifier_seq)
        kind = SyntaxKind::TypeSpecifierSeq;
    bool all_plain =
        facts.has_defining_type_specifier && plain == pending.size() - mark;
    facts.node = finish_node(kind, mark, first,
                             SyntaxFacts().with(SyntaxFact::Plain, all_plain));
    return facts.node;
}

/*
 * [dcl.type.simple]:
 *
 *     simple-type-specifier:
 *         nested-name-specifier_opt type-name
 *         nested-name-specifier template simple-template-id
 *         decltype-specifier
 *         placeholder-type-specifier
 *         nested-name-specifier_opt template-name
 *         ...
 *
 *     type-name:
 *         class-name
 *         enum-name
 *         typedef-name
 *
 * The first alternative: a type-name alone passes through as its token.
 */
NodeIndex Parser::simple_type_specifier_with_name()
{
    size_t mark = begin_node();
    TokenIndex first = position;
    ScopeIndex scope = 0;
    bool known = false;
    NodeIndex qualifier = nested_name_specifier(&scope, &known);
    if (failed())
        return 0;
    bool template_keyword = qualifier && accept(StandardKeyword::Template);
    if (!at_identifier())
        return expected("a type-name", "dcl.type.simple");
    uint32_t name = tokens.identifier(position);
    size_t name_mark = begin_node();
    TokenIndex name_first = position;
    add_token();
    NameKind kind = NameKind::NotDeclared;
    bool dependent = qualifier && qualifier_dependent;
    ScopeIndex region = 0;
    if (!qualifier)
        kind = names.lookup_unqualified(name, region, dependent);
    else if (known)
        kind =
            lookup_qualified_or_specialization(scope, name, region, dependent);
    if (kind == NameKind::TemplateName && !at(PreprocessingOpOrPunc::Less))
        tree.template_names_as_types.append(name_first);
    /* ([temp.names]/4: whatever the name is, without template it is no
       template-name here, and no reading of a < after it is a
       decl-specifier's) */
    bool type_argument = qualifier && qualifier_dependent &&
                         !template_keyword && type_argument_follows();
    if (at(PreprocessingOpOrPunc::Less) && qualifier && qualifier_dependent &&
        !template_keyword && !type_argument)
        return violates_whatever_the_names(
            "template before a dependent template-name", "temp.names",
            name_first);
    if (at(PreprocessingOpOrPunc::Less)) {
        bool is_template_id = false;
        if (qualifier && (!known || kind == NameKind::NotDeclared))
            /* (or one classify() took for a member type template) */
            is_template_id =
                template_keyword || type_argument ||
                (!qualifier_dependent &&
                 names.declared_only_as_member_type_template(name));
        else
            is_template_id =
                names_template(kind, qualifier != 0, template_keyword);
        if (is_template_id) {
            template_id_rest(name_mark, name_first,
                             SyntaxKind::SimpleTemplateId);
            if (failed())
                return 0;
            if (kind == NameKind::TemplateName && region)
                region = specialization_region(region, name_first, position);
        }
    } else if (template_keyword) {
        return expected("a simple-template-id after template",
                        "dcl.type.simple");
    }
    /* the class the type-name names (a class template's, for one of its
       specializations): a typedef-name of it names its members too.  Set
       after the template-argument-list, whose own type-names set it too
       ([dcl.typedef]/2: typedef duration<long, ratio<3>> hours;
       hours::rep). */
    last_type_region = region;
    if (!qualifier)
        return 0;
    return finish_node(SyntaxKind::SimpleTypeSpecifier, mark, first);
}

/*
 * [dcl.type.elab]:
 *
 *     elaborated-type-specifier:
 *         class-key attribute-specifier-seq_opt nested-name-specifier_opt identifier
 *         class-key simple-template-id
 *         class-key nested-name-specifier template_opt simple-template-id
 *         elaborated-enum-specifier
 *
 * and, when a '{' or a base-clause follows the head, [class.pre]'s
 *
 *     class-specifier:
 *         class-head { member-specification_opt }
 *
 *     class-head:
 *         class-key attribute-specifier-seq_opt class-head-name class-virt-specifier_opt base-clause_opt
 *         class-key attribute-specifier-seq_opt base-clause_opt
 *
 *     class-head-name:
 *         nested-name-specifier_opt class-name
 *
 *     class-virt-specifier:
 *         final
 *
 *     class-name:
 *         identifier
 *         simple-template-id
 *
 *     class-key:
 *         class
 *         struct
 *         union
 *
 * Templates are P7's; elaborated-enum-specifier is enum-specifier.cpp's.  A
 * class-specifier makes the class's region in declared_names: its members'
 * scope ([basic.scope.class]), which the class-name carries.
 * [basic.scope.pdecl]/3: "The point of declaration for a class or class
 * template first declared by a class-specifier is immediately after the
 * identifier or simple-template-id (if any) in its class-head", so before
 * its base-clause.  [basic.scope.pdecl]/7: an elaborated-type-specifier
 * that names nothing declared yet declares the class, in the current scope
 * when it is the declaration "class-key attribute-specifier-seq_opt
 * identifier ;", else in "the smallest namespace or block scope that
 * contains the declaration", and as a friend nowhere lookup finds it
 * ([basic.scope.pdecl]/13).
 */
NodeIndex Parser::elaborated_or_class_specifier(DeclSpecifierFacts &facts)
{
    size_t mark = begin_node();
    TokenIndex first = position;
    bool union_key = at_word("union");
    add_token(); /* class-key */
    TokenIndex attributes_at = position;
    NodeIndex attributes = attribute_specifier_seq();
    if (failed())
        return 0;
    /* [ext:clang_nullability] on a class: _Nullable lets pointers to it,
       a smart pointer's, be qualified; no effect here, so it is no part of
       the tree */
    while (extension_keyword_of(peek()) == ExtensionKeyword::Nullability &&
           spelled("_Nullable")) {
        consume();
        if (!at_attribute_specifier())
            break;
        NodeIndex more = attribute_specifier_seq();
        if (failed())
            return 0;
        if (!attributes)
            attributes = more;
    }
    ScopeIndex scope = 0;
    bool known = false;
    NodeIndex qualifier = 0;
    size_t name_mark = begin_node();
    TokenIndex name_first = position;
    if (nested_name_specifier_follows(0)) {
        qualifier = nested_name_specifier(&scope, &known);
        if (failed())
            return 0;
    }
    uint32_t name = 0;
    bool template_id = false;
    ScopeIndex primary = 0;
    TokenIndex template_id_first = 0, template_id_end = 0;
    if (qualifier)
        accept(StandardKeyword::Template);
    if (at_identifier()) {
        name = tokens.identifier(position);
        size_t id_mark = begin_node();
        TokenIndex id_first = position;
        add_token();
        if (at(PreprocessingOpOrPunc::Less)) {
            /* class-name: simple-template-id, a class template's partial or
               explicit specialization, or an elaborated name of one.
               [temp.names]/2: its name is a template-name, and
               [dcl.type.elab]/1 a class template's (one the parser cannot
               look up after a qualifier is taken as one) */
            if (!qualifier || known) {
                NameKind kind{};
                if (qualifier)
                    kind = names.lookup_qualified(scope, name, primary);
                else
                    kind = names.lookup_unqualified(name, primary);
                /* (a name declared nowhere is not a later step's) */
                if (kind == NameKind::NotDeclared && !qualifier &&
                    undeclared_for_certain(name, true))
                    return violates_whatever_the_names(
                        "a class template's name before the "
                        "template-argument-list, not an undeclared name",
                        "dcl.type.elab", id_first);
                if (kind != NameKind::TemplateName)
                    return violates("a class template's name before the "
                                    "template-argument-list",
                                    "dcl.type.elab", id_first);
            }
            template_id_rest(id_mark, id_first, SyntaxKind::SimpleTemplateId);
            if (failed())
                return 0;
            template_id = true;
            template_id_first = id_first;
            template_id_end = position;
        }
    } else if (qualifier) {
        return expected("an identifier after the nested-name-specifier",
                        "dcl.type.elab");
    }
    /* [dcl.type]/1: a type-specifier-seq (a type-id's) has no
       class-specifier: a '{' after its elaborated-type-specifier is the
       next production's */
    bool final_ = name && (at_word("final") || at_word("__final")) &&
                  (at(PreprocessingOpOrPunc::LeftBrace, 1) ||
                   at(PreprocessingOpOrPunc::Colon, 1));
    bool definition = (!facts.type_specifier_seq || facts.definitions_parsed) &&
                      (final_ || at(PreprocessingOpOrPunc::LeftBrace) ||
                       at(PreprocessingOpOrPunc::Colon));
    /* ([impl.clang]: reported, and the class befriended as one named) */
    if (definition && facts.friend_ && name &&
        at(PreprocessingOpOrPunc::LeftBrace)) {
        violation("cannot define a type in a friend declaration",
                  "class.friend", position);
        for (unsigned skipped = group_end(0); skipped; skipped--)
            consume();
        definition = false;
    }
    if (definition && facts.friend_)
        return violates("cannot define a type in a friend declaration",
                        "class.friend", facts.friend_at);
    if (definition) {
        /* [class.friend]/2: "A class shall not be defined in a friend
           declaration." */
        if (qualifier && !facts.friend_)
            finish_node(SyntaxKind::ClassHeadName, name_mark, name_first);
        if (final_) {
            virt_specifier_extension();
            add_token();
        }
        /* the class's region: in the namespace or class a
           nested-name-specifier names ([class.mem]/2: a class nested in
           another is its member), else in the current scope */
        ScopeIndex outer = names.current();
        if (qualifier && known)
            names.reenter(scope);
        ScopeIndex region = names.enter(ScopeKind::Class);
        names.reenter(outer);
        if (name && !qualifier && !template_id) {
            names.define_type(names.declaring_scope(), name, region);
            names.declare(name, declared_kind(NameKind::TypeName), region);
        } else if (name && known && !template_id) {
            names.define_type(scope, name, region);
            /* a member class declared in its class before (class
               const_iterator;) keeps its kind: a template-head before
               C<T>::X is the enclosing class template's ([temp.mem]/1:
               LLVM's IntervalMap<...>::const_iterator) */
            ScopeIndex declared_region{};
            bool declared_dependent = false;
            NameKind kind = declared_kind(NameKind::TypeName);
            if (kind == NameKind::TemplateName &&
                names.kind_of(scope) == ScopeKind::Class &&
                names.lookup_qualified(scope, name, declared_region,
                                       declared_dependent) ==
                    NameKind::TypeName)
                kind = NameKind::TypeName;
            names.declare_in(scope, name, kind, region);
        }
        if (at(PreprocessingOpOrPunc::Colon)) {
            /* [basic.lookup.unqual]/7: after a qualified class-head-name,
               the nominated class's or namespace's names are found */
            if (qualifier && known && !names.within_template())
                names.reenter(scope);
            /* (in a template: from the class's own region, which the
               nominated class encloses, so the template's parameters stay
               found: LLVM's IntervalMap<...>::iterator : public
               const_iterator) */
            else if (qualifier && known)
                names.reenter(region);
            base_clause(region);
            names.reenter(outer);
            if (failed())
                return 0;
        }
        finish_node(SyntaxKind::ClassHead, mark, first);
        if (!at(PreprocessingOpOrPunc::LeftBrace))
            return expected("'{' to begin the member-specification",
                            "class.pre");
        /* [temp.expl.spec]/7, [temp.class.spec.mfunc]/1: an explicit or a
           partial specialization has its own members, which a member
           defined outside it (a mem-initializer's names) finds */
        if (template_id && primary) {
            specialization_regions.append({.primary = primary,
                                           .region = region,
                                           .first = template_id_first,
                                           .end = template_id_end});
            names.add_specialization(primary, region);
        }
        class_body(name, region, template_id);
        if (failed())
            return 0;
        /* [class.union.anon]/1: "The names of the members of an anonymous
           union are bound in the scope inherited from the scope of the
           anonymous union declaration"; an unnamed struct so is clang's
           extension: a name in the enclosing class finds them */
        if (!name && !qualifier && at(PreprocessingOpOrPunc::Semicolon) &&
            (names.kind_of(names.declaring_scope()) == ScopeKind::Class ||
             (union_key &&
              names.kind_of(names.declaring_scope()) == ScopeKind::Namespace)))
            names.add_base(names.declaring_scope(), region);
        facts.declares_type = true;
        /* [dcl.typedef]/2: a typedef-name declared with the class names its
           members too: typedef struct A { int m; } B; sizeof(B::m) */
        facts.type_region = region;
        return finish_node(SyntaxKind::ClassSpecifier, mark, first);
    }
    if (!name)
        return expected("an identifier or '{'", "dcl.type.elab");
    facts.declares_type = true;
    facts.elaborated = true;
    facts.elaborated_at = first;
    /* (and a partial specialization's declaration: a template-head's
       class-key nested-name-specifier simple-template-id ;, [temp.class.spec]/1;
       analysis judges where it may be declared) */
    facts.elaborated_declaring_form =
        !qualifier ||
        (template_id && template_scope == names.declaring_scope());
    /* [ext.gnu] GCC's attributes are not the standard's
       attribute-specifier-seq this rule is about */
    if (attributes && !only_gnu_attributes(tree, attributes)) {
        facts.elaborated_attributes = true;
        facts.elaborated_attributes_at = attributes_at;
    }
    NameKind found = NameKind::NotDeclared;
    if (!qualifier && !template_id)
        found = names.lookup_elaborated(name);
    /* [dcl.type.elab], [basic.scope.pdecl]/7: class-key identifier ;
       declares the class in this scope, whatever an enclosing one has; a
       type-id's 'new class P;' is no declaration */
    bool alone = !facts.type_specifier_seq && facts.count == 0 &&
                 at(PreprocessingOpOrPunc::Semicolon);
    bool hides = alone && !names.declares_itself(name);
    /* [ext.microsoft] friend class X; of no declared X declares it, visible,
       in the innermost enclosing namespace (not a friend class template's:
       its own template-head makes it no class) */
    if (!qualifier && !template_id && facts.friend_ &&
        !(names.within_template() && !names.within_class_template_member()) &&
        at(PreprocessingOpOrPunc::Semicolon) &&
        found == NameKind::NotDeclared &&
        tokens.files.behavior.microsoft_compatibility) {
        ScopeIndex outer = names.current();
        ScopeIndex region = names.enter(ScopeKind::Class);
        names.reenter(outer);
        names.declare_in(names.nearest_namespace_or_block(), name,
                         NameKind::TypeName, region);
    }
    /* (`friend class X;` declares no X; friend class X *f(); names X as any
       other function's declaration does) */
    bool befriended = facts.friend_ && at(PreprocessingOpOrPunc::Semicolon);
    if (!qualifier && !template_id && !befriended &&
        ((found != NameKind::TypeName && found != NameKind::TemplateName) ||
         hides)) {
        /* the class's region, empty until a class-specifier defines it
           (names.define_type): a typedef-name of the class made before
           the definition finds its members */
        ScopeIndex outer = names.current();
        ScopeIndex region = names.enter(ScopeKind::Class);
        names.reenter(outer);
        /* [temp.dep.type]: a class template's member class is a dependent
           type; declared and not yet defined, its members are unknown, so
           Segment::Delete(p); is no declaration ([temp.res]/6) */
        if (alone)
            names.declare(name, declared_kind(NameKind::TypeName), region,
                          names.within_class_template_member());
        else
            names.declare_in(names.nearest_namespace_or_block(), name,
                             NameKind::TypeName, region);
    }
    ScopeIndex type_region = 0;
    names.types_only_lookups(true);
    if (!qualifier)
        names.lookup_unqualified(name, type_region);
    else if (scope)
        lookup_qualified_or_specialization(scope, name, type_region,
                                           none_value);
    names.types_only_lookups(false);
    if (type_region)
        facts.type_region = type_region;
    return finish_node(SyntaxKind::ElaboratedTypeSpecifier, mark, first);
}

/*
 * [dcl.type.decltype]:
 *
 *     decltype-specifier:
 *       decltype ( expression )
 *
 * [dcl.spec.auto]:
 *
 *     placeholder-type-specifier:
 *       type-constraint_opt auto
 *       type-constraint_opt decltype ( auto )
 *
 * [dcl.type.decltype]/1: "For an expression E, the type denoted by
 * decltype(E) is defined as follows": whether E is an unparenthesized
 * id-expression or class member access is what the tree says (a
 * parenthesized one is a primary-expression node).
 */
NodeIndex Parser::decltype_specifier()
{
    /* [temp.names]/3: a > in brackets nested in a template-argument-list
       is an operator */
    FlagSet greater(greater_is_operator, true);
    size_t mark = begin_node();
    TokenIndex first = position;
    add_token();
    if (!at(PreprocessingOpOrPunc::LeftParenthesis))
        return expected("'(' after decltype", "dcl.type.decltype");
    SyntaxKind kind = SyntaxKind::DecltypeSpecifier;
    if (at(StandardKeyword::Auto, 1) &&
        at(PreprocessingOpOrPunc::RightParenthesis, 2)) {
        kind = SyntaxKind::PlaceholderTypeSpecifier;
        add_token();
        add_token();
        add_token();
    } else {
        add_token();
        expression();
        if (failed())
            return 0;
        if (!accept(PreprocessingOpOrPunc::RightParenthesis))
            return expected("')' to close the operand of decltype",
                            "dcl.type.decltype");
    }
    return finish_node(kind, mark, first);
}

} // namespace cplusplus

} // extern "C++"
