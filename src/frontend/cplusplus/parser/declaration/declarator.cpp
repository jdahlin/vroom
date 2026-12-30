/*
 * declarator.cpp: [dcl.decl] Declarators.
 *
 *     init-declarator-list:
 *         init-declarator
 *         init-declarator-list , init-declarator
 *
 * [dcl.decl]/1: "A declarator declares a single variable, function, or
 * type, within a declaration."  The parse also records what the
 * declarator declares as far as the grammar needs it (declarator_facts):
 * its declarator-id, and the first derivation applied to it
 * ([dcl.meaning]/1).
 */
module;

#include <stddef.h>
#include <stdint.h>

module cplusplus;

import :internal;

extern "C++" {

namespace cplusplus
{

/*
 * [basic.scope.declarative]/1: the name the declarator declares, as what
 * the decl-specifier-seq and the declarator make it: a typedef-name, a
 * function, or another entity.  [dcl.typedef]/2: a typedef-name is a
 * synonym of its type; of a class's, the class's members are found
 * through it ([basic.lookup.qual]/1).
 */
void Parser::declare_declarator(const DeclSpecifierFacts &specifiers,
                                const DeclaratorFacts &facts)
{
    NameKind kind = NameKind::Other;
    if (facts.first == Derivation::Function)
        kind = NameKind::Function;
    ScopeIndex region = 0;
    if (specifiers.typedef_) {
        kind = NameKind::TypeName;
        if (facts.first == Derivation::None)
            region = specifiers.type_region;
        record_alias_arguments(facts.name, region, specifiers.node);
    }
    /* (outside every template nothing is dependent: typedef A<X> w; with A an
       alias template the parser cannot follow is as using w = A<X>) */
    names.declare(facts.name, declared_kind(kind), region,
                  specifiers.typedef_ && specifiers.dependent &&
                      names.in_template());
}

/*
 *     init-declarator:
 *         declarator initializer_opt
 *         declarator requires-clause
 *
 * With first, the declarator is the last pending child already (the
 * caller parsed it to see whether the declaration is a function-definition).
 * [dcl.decl]/3: "The optional requires-clause in an init-declarator or
 * member-declarator shall be present only if the declarator declares a
 * templated function" is semantic: the grammar takes it after any.
 */
NodeIndex Parser::init_declarator(const DeclSpecifierFacts &specifiers,
                                  DeclaratorFacts &facts, bool first)
{
    size_t mark = 0;
    TokenIndex first_token;
    if (first) {
        mark = pending.size() - 1;
        SyntaxChild c = pending.back();
        if (c.is_token())
            first_token = TokenIndex{c.index()};
        else
            first_token = tree[c.node()].first_token;
    } else {
        mark = begin_node();
        first_token = position;
        facts.typeless = !specifiers.has_defining_type_specifier;
        declarator(DeclaratorForm::Concrete, facts);
        if (failed())
            return 0;
        /* [basic.scope.pdecl]/1: the point of declaration is after the
           complete declarator, before the initializer */
        if (facts.name && !facts.qualified_id)
            declare_declarator(specifiers, facts);
    }
    /* init-declarator: declarator requires-clause ([dcl.decl]/1); that
       its declarator declares a templated function is [dcl.decl]/3's
       semantic rule */
    if (at(StandardKeyword::Requires) && facts.first != Derivation::Function &&
        facts.first != Derivation::None &&
        !misplaced_requires_clause(
            "trailing requires clause can only be used when declaring a "
            "function"))
        return 0;
    if (at(StandardKeyword::Requires)) {
        requires_clause();
        if (failed())
            return 0;
        return finish_node(SyntaxKind::InitDeclarator, mark, first_token);
    }
    /* [class.static.data]/3: "The initializer expression in the definition
       of a static data member is in the scope of its class" */
    ScopeIndex outer = names.current();
    if (facts.has_member_of)
        names.reenter(facts.member_of);
    FlagSet detour(lookup_in_member_scope,
                   lookup_in_member_scope || facts.has_member_of);
    NodeIndex init = initializer();
    names.reenter(outer);
    if (!init && !failed())
        return 0; /* no initializer: the declarator passes through */
    if (failed())
        return 0;
    return finish_node(SyntaxKind::InitDeclarator, mark, first_token);
}

bool Parser::misplaced_requires_clause(const char *rule)
{
    size_t mark = pending.size();
    violation(rule, "dcl.decl", position);
    requires_clause();
    if (failed())
        return false;
    pending.resize(mark);
    return true;
}

/*
 *     declarator:
 *         ptr-declarator
 *         noptr-declarator parameters-and-qualifiers trailing-return-type
 *
 *     abstract-declarator:
 *         ptr-abstract-declarator
 *         noptr-abstract-declarator_opt parameters-and-qualifiers trailing-return-type
 *         abstract-pack-declarator
 *
 * The second alternatives are the first with a trailing-return-type after
 * the last parameters-and-qualifiers: the noptr part ends with them, which
 * the ptr-declarator parse finds first; the trailing-return-type is then
 * added around it.  abstract-pack-declarator is P7's.
 *
 * [ext:gnu_attributes]: before the declarators of a list after the first (the
 * first one's are decl-specifiers):
 *
 *     declarator:
 *         gnu-attribute-specifier-seq declarator
 */
NodeIndex Parser::declarator(DeclaratorForm form, DeclaratorFacts &facts)
{
    size_t outer_mark = begin_node();
    TokenIndex outer_first = position;
    const bool attributed =
        form == DeclaratorForm::Concrete && at_gnu_attribute();
    if (attributed) {
        gnu_attributes_opt();
        if (failed())
            return 0;
    }
    size_t mark = begin_node();
    TokenIndex first = position;
    ptr_declarator(form, facts);
    if (failed())
        return 0;
    if (!at(PreprocessingOpOrPunc::Arrow)) {
        /* [ext.gnu] */
        if (attributed || gnu_declarator_suffix_follows(facts))
            return gnu_declarator_suffix(outer_mark, outer_first, facts);
        return facts.node;
    }
    /* [dcl.fct]/2 (CWG1223): '->' after a declarator of specifiers without
       auto is no trailing-return-type's where the tokens may be an
       expression */
    if (speculation > recovery_level && !after_placeholder(mark, first))
        return facts.node;
    /* [dcl.fct]/2's second form: only after parameters-and-qualifiers that
       are the declarator's last part */
    const SyntaxChild last = pending.back();
    if (last.is_token() ||
        (tree[last.node()].kind != SyntaxKind::NoptrDeclarator &&
         tree[last.node()].kind != SyntaxKind::NoptrAbstractDeclarator &&
         tree[last.node()].kind != SyntaxKind::ParametersAndQualifiers))
        return expected("parameters-and-qualifiers before '->'", "dcl.decl");
    /* [basic.scope.param]/1: the parameters' scope "ends at the end of
       that function declarator", after the trailing-return-type */
    ScopeIndex outside_parameters = names.current();
    if (facts.has_parameters)
        names.reenter(facts.parameters);
    trailing_return_type();
    /* back to where the declarator is, not to the scope the parameters were
       made in: a member declared outside its class has its parameters in
       the class's scope ([basic.scope.class]/1) */
    if (facts.has_parameters)
        names.reenter(outside_parameters);
    if (failed())
        return 0;
    facts.trailing_return = true;
    SyntaxKind kind = SyntaxKind::Declarator;
    if (!facts.has_id)
        kind = SyntaxKind::AbstractDeclarator;
    facts.node = finish_node(kind, mark, first);
    if (attributed || gnu_declarator_suffix_follows(facts)) /* [ext.gnu] */
        return gnu_declarator_suffix(outer_mark, outer_first, facts);
    return facts.node;
}

/*
 *     ptr-declarator:
 *         noptr-declarator
 *         ptr-operator ptr-declarator
 *
 *     ptr-abstract-declarator:
 *         noptr-abstract-declarator
 *         ptr-operator ptr-abstract-declarator_opt
 *
 * [dcl.ptr]/1, [dcl.ref]/1, [dcl.mptr]/1: in T D where D is ptr-operator
 * D1, the ptr-operator applies to what D1 declares after D1's own parts:
 * it is the first derivation only when D1 has none.
 */
NodeIndex Parser::ptr_declarator(DeclaratorForm form, DeclaratorFacts &facts)
{
    /* [ext:clang_nullability] a calling convention (__cdecl, ...) before a
       declarator, as in void (__stdcall *p)(): no effect here, so it is no
       part of the tree */
    while (extension_keyword_of(peek()) == ExtensionKeyword::Nullability)
        consume();
    if (!at_ptr_operator())
        return noptr_declarator(form, facts);
    size_t mark = begin_node();
    TokenIndex first = position;
    Derivation kind = Derivation::None;
    ptr_operator(&kind);
    if (failed())
        return 0;
    /* [dcl.ref]/5: "There shall be no references to references": a
       reference ptr-operator whose ptr-declarator starts with another */
    if (kind == Derivation::Reference &&
        (at(PreprocessingOpOrPunc::Ampersand) ||
         at(PreprocessingOpOrPunc::AmpersandAmpersand)))
        return violates("no reference to a reference", "dcl.ref", position);
    /* [ext:clang_unnamed_parenthesized_pack]: ptr-operator ... before the
       ) of ( ptr-abstract-declarator ) */
    if (facts.parenthesized && form == DeclaratorForm::Either &&
        at(PreprocessingOpOrPunc::Ellipsis) &&
        at(PreprocessingOpOrPunc::RightParenthesis, 1)) {
        add_token();
        facts.pack = true;
        if (facts.first == Derivation::None)
            facts.first = kind;
        facts.node =
            finish_node(SyntaxKind::PtrAbstractDeclarator, mark, first);
        return facts.node;
    }
    bool inner = form != DeclaratorForm::Abstract || at_ptr_operator() ||
                 at(PreprocessingOpOrPunc::LeftParenthesis) ||
                 at(PreprocessingOpOrPunc::LeftBracket);
    if (form == DeclaratorForm::Either &&
        !(at_identifier() || at(PreprocessingOpOrPunc::ColonColon) ||
          at(PreprocessingOpOrPunc::Tilde) || named_pack_follows() ||
          abstract_pack_follows() || at_ptr_operator() ||
          at(PreprocessingOpOrPunc::LeftParenthesis) ||
          at(PreprocessingOpOrPunc::LeftBracket)))
        inner = false;
    if (inner) {
        ptr_declarator(form, facts);
        if (failed())
            return 0;
    }
    if (facts.first == Derivation::None)
        facts.first = kind;
    SyntaxKind node = SyntaxKind::PtrDeclarator;
    if (!facts.has_id)
        node = SyntaxKind::PtrAbstractDeclarator;
    facts.node = finish_node(node, mark, first, plain_since(mark));
    return facts.node;
}

/* [class.static.data]/3: a declarator-id that names an object of the class,
   as its definition does; none of its parentheses are parameters' */
bool Parser::names_data_member(const DeclaratorFacts &facts)
{
    if (!facts.has_member_of ||
        tokens[facts.id_first].kind != TokenKind::Identifier)
        return false;
    NameKind kind = names.lookup_qualified(facts.member_of,
                                           tokens.identifier(facts.id_first));
    return kind == NameKind::Other || kind == NameKind::VariableTemplate;
}

/* [basic.lookup.unqual]/13, /14: a name in the definition of a static data
   member, or of a variable of a namespace defined outside it, is looked up
   in the class or the namespace of its declarator-id first */
bool Parser::declared_for_member(const DeclaratorFacts &facts, uint32_t name)
{
    if (!facts.has_member_of)
        return false;
    ScopeIndex outer = names.current();
    names.reenter(facts.member_of);
    ScopeIndex found = {};
    bool dependent = false;
    NameKind kind = names.lookup_unqualified(name, found, dependent);
    names.reenter(outer);
    return kind != NameKind::NotDeclared;
}

/* whether the qualified names at the current ( are types without typename:
   [temp.res]/5's, those of a declarator with a qualified declarator-id, of a
   function; and outside a template, where a name is never dependent, those
   that make no initializer */
bool Parser::parameter_types_implied(const DeclaratorFacts &facts)
{
    const bool member = facts.qualified_id && !names_data_member(facts);
    if (names.within_template())
        return member && template_scope == names.declaring_scope() &&
               tokens.files.behavior.has(LanguageFeature::ImplicitTypename);
    unsigned length = 0;
    NameClass named = classify_name(1, &length, false);
    if (member || block_scope || length < 2 ||
        (named != NameClass::Dependent && named != NameClass::Unknown))
        return member;
    TentativeParse attempt(*this);
    if (!parenthesized_expression_list("')' to close the initializer",
                                       "dcl.init"))
        return true;
    return !at(PreprocessingOpOrPunc::Semicolon) &&
           !at(PreprocessingOpOrPunc::Comma);
}

/*
 *     noptr-declarator:
 *         declarator-id attribute-specifier-seq_opt
 *         noptr-declarator parameters-and-qualifiers
 *         noptr-declarator [ constant-expression_opt ] attribute-specifier-seq_opt
 *         ( ptr-declarator )
 *
 *     noptr-abstract-declarator:
 *         noptr-abstract-declarator_opt parameters-and-qualifiers
 *         noptr-abstract-declarator_opt [ constant-expression_opt ] attribute-specifier-seq_opt
 *         ( ptr-abstract-declarator )
 *
 * An attribute-specifier-seq follows only a declarator-id or an array's ']':
 * [[ anywhere else in a declarator is no attribute-specifier, and
 * [dcl.attr.grammar]/7 forbids it.  [ext:gnu_attributes] GNU attributes may
 * open the parentheses (clang's ParseParenDeclarator):
 *
 *     noptr-declarator:
 *         ( gnu-attribute-specifier-seq ptr-declarator )
 */
/* ... before a declarator-id */
bool Parser::named_pack_follows()
{
    return (at(PreprocessingOpOrPunc::Ellipsis) &&
            (at_identifier(1) || at(PreprocessingOpOrPunc::ColonColon, 1) ||
             at(StandardKeyword::Operator, 1)));
}

/* ... with no declarator-id after it, not before ')' */
bool Parser::abstract_pack_follows()
{
    return at(PreprocessingOpOrPunc::Ellipsis) &&
           tokens.files.behavior.has(LanguageFeature::VariadicTemplates) &&
           !named_pack_follows() &&
           !at(PreprocessingOpOrPunc::RightParenthesis, 1);
}

NodeIndex Parser::noptr_declarator(DeclaratorForm form, DeclaratorFacts &facts)
{
    size_t mark = begin_node();
    TokenIndex first = position;
    bool head = false;
    if (at(PreprocessingOpOrPunc::LeftBracket) &&
        at(PreprocessingOpOrPunc::LeftBracket, 1))
        return misplaced_attribute_brackets();
    if (at(PreprocessingOpOrPunc::LeftBracket) &&
        form == DeclaratorForm::Concrete)
        /* [ identifier-list ]: a structured binding ([dcl.struct.bind]): P5 */
        return beyond_this_step();
    if (at(PreprocessingOpOrPunc::LeftParenthesis) &&
        form == DeclaratorForm::Abstract && !parameters_follow(form) &&
        !(at_ptr_operator_at(1) || at_gnu_attribute(1) ||
          at(PreprocessingOpOrPunc::LeftParenthesis, 1) ||
          at(PreprocessingOpOrPunc::LeftBracket, 1))) {
        /* ( ptr-abstract-declarator ) needs a ptr-abstract-declarator: a
           ( before anything else is not this declarator's (int(0) in
           auto (*p)() -> int(0); is an initializer) */
        return 0;
    }
    if (at(PreprocessingOpOrPunc::LeftParenthesis) &&
        !(form != DeclaratorForm::Concrete && parameters_follow(form))) {
        /* ( ptr-declarator ) */
        add_token();
        /* [ext:gnu_attributes] attributes at the start of the parentheses:
           __attribute__ or a calling convention (int (__cdecl *f)(void)),
           [impl.clang] no __declspec there */
        while (at_gnu_attribute() &&
               extension_keyword_of(peek(0)) != ExtensionKeyword::Declspec) {
            gnu_attribute_specifier();
            if (failed())
                return {};
        }
        const bool outer = facts.parenthesized;
        facts.parenthesized = true;
        ptr_declarator(form, facts);
        facts.parenthesized = outer;
        if (failed())
            return 0;
        if (at(StandardKeyword::Requires) &&
            !misplaced_requires_clause("trailing requires clause should be "
                                       "placed outside parentheses"))
            return 0;
        if (!accept(PreprocessingOpOrPunc::RightParenthesis))
            return expected("')' to close the declarator", "dcl.decl");
        head = true;
    } else if (form != DeclaratorForm::Abstract &&
               (at_identifier() || at(PreprocessingOpOrPunc::ColonColon) ||
                at(PreprocessingOpOrPunc::Tilde) || named_pack_follows() ||
                at(StandardKeyword::Operator) ||
                /* decltype-specifier :: ([expr.prim.id.qual]) */
                (at(StandardKeyword::Decltype) &&
                 at(PreprocessingOpOrPunc::ColonColon, group_end(1))))) {
        declarator_id(facts);
        if (failed())
            return 0;
        head = true;
        /* declarator-id attribute-specifier-seq_opt */
        attribute_specifier_seq();
        if (failed())
            return 0;
    } else if (form != DeclaratorForm::Concrete && abstract_pack_follows()) {
        /* [dcl.fct]/1: noptr-abstract-pack-declarator: ... ([temp.variadic]
           /4: a parameter pack whose name is omitted).  A ... before ')'
           is the parameter-declaration-clause's: a pack or a C variadic
           function's ellipsis, which [dcl.fct]/? tells apart by whether the
           type names an unexpanded pack, a semantic question */
        add_token();
        facts.pack = true;
        head = true;
    } else if (form == DeclaratorForm::Concrete) {
        return expected("a declarator", "dcl.decl");
    }

    unsigned suffixes = 0;
    for (;;) {
        if (at(PreprocessingOpOrPunc::LeftBracket) &&
            at(PreprocessingOpOrPunc::LeftBracket, 1))
            return misplaced_attribute_brackets();
        if (at(PreprocessingOpOrPunc::LeftBracket)) {
            add_token();
            if (!at(PreprocessingOpOrPunc::RightBracket)) {
                constant_expression();
                if (failed())
                    return 0;
            }
            if (!accept(PreprocessingOpOrPunc::RightBracket))
                return expected("']' to close the array bound", "dcl.array");
            attribute_specifier_seq(true);
            if (failed())
                return 0;
            if (facts.first == Derivation::None)
                facts.first = Derivation::Array;
        } else if (at(PreprocessingOpOrPunc::LeftParenthesis) &&
                   (head || suffixes || form != DeclaratorForm::Concrete)) {
            NodeIndex clause;
            if (form != DeclaratorForm::Concrete) {
                if (!parameters_follow(form))
                    break;
                clause = parameters_and_qualifiers(facts.parameters);
                if (failed())
                    return 0;
                facts.has_parameters = true;
            } else {
                /* ([basic.lookup.argdep]: T x(f(a)); with f a hidden friend,
                   no type: an initializer; a member has none) */
                if (!member_declarator_context) {
                    /* (what follows X<T>::on is looked up in X<T>,
                       [basic.scope.class]/1: its R (*)(int) is a parameter) */
                    ScopeIndex outside = names.current();
                    if (facts.has_member_of)
                        names.reenter(facts.member_of);
                    bool initializer = call_of_undeclared_name(1);
                    names.reenter(outside);
                    if (initializer)
                        break;
                }
                /* [dcl.ambig.res]/1: "the resolution is to consider any
                   construct that could possibly be a declaration a
                   declaration": parameters, unless they do not parse; then
                   the ( is an initializer's */
                FailureState failed_with;
                bool parsed = false;
                {
                    TentativeParse attempt(*this);
                    /* [temp.res]/5: so are those of a declarator with a
                       qualified declarator-id, of a function: a static data
                       member's S::value is its initializer */
                    FlagSet implicit(parameters_implicit_typename,
                                     parameters_implicit_typename ||
                                         parameter_types_implied(facts));
                    /* a member's parameters are in its class's scope
                       ([basic.scope.class]/1), and so its body */
                    ScopeIndex outer = names.current();
                    ScopedValue friends(names.befriended);
                    if (facts.has_member_of) {
                        if (names.is_class(outer) && facts.member_of != outer)
                            names.befriended = {.member_of = facts.member_of,
                                                .after = outer};
                        names.reenter(facts.member_of);
                    }
                    FlagSet detour(lookup_in_member_scope,
                                   lookup_in_member_scope ||
                                       facts.has_member_of);
                    clause = parameters_and_qualifiers(facts.parameters);
                    names.reenter(outer);
                    if (!failed()) {
                        attempt.commit();
                        parsed = true;
                        facts.has_parameters = true;
                    } else {
                        failed_with = failure;
                    }
                }
                if (!parsed) {
                    /* C++23's explicit object parameter (this ...) is a
                       member function's: in a block, T x(this, ...) is
                       an initializer */
                    bool this_argument =
                        block_scope && at(StandardKeyword::This, 1);
                    /* ([dcl.ambig.res]/1: what is no parameters whatever
                       type its unknown names are, S::I::f(3), is the
                       initializer; as parenthesized_type_id does) */
                    if (failed_with.beyond_step && !this_argument &&
                        !unknown_names_are_types && block_scope) {
                        TentativeParse attempt(*this);
                        FlagSet as_types(unknown_names_are_types, true);
                        DeclaratorFacts read;
                        parameters_and_qualifiers(read.parameters);
                        if (failed() && !failure.beyond_step)
                            failed_with = failure;
                    }
                    if (failed_with.beyond_step && !this_argument) {
                        failure = failed_with;
                        return 0;
                    }
                    /* (a member has no parenthesized initializer,
                       [class.mem]: parameters that break a rule whatever
                       the names are its error) */
                    if (member_declarator_context &&
                        failed_with.whatever_the_names) {
                        failure = failed_with;
                        return {};
                    }
                    /* ... but only when the parenthesis could hold an
                       expression-list: one that starts with a
                       decl-specifier other than a type a functional cast
                       could name (int(1), S{}) cannot */
                    if (!parenthesis_could_be_initializer()) {
                        failure = failed_with;
                        return 0;
                    }
                    /* (a name no declaration has after the ( is no
                       initializer's either, unless it is called, f(a)
                       or f<T>(a), which argument-dependent lookup may find
                       ([basic.lookup.argdep]): the parameters' error is
                       the declaration's, [impl.clang] "unknown type
                       name"; a member has no parenthesized initializer,
                       [class.mem]; the declarator's own name is declared
                       in its initializer, [basic.scope.pdecl]/1) */
                    if (at_identifier(1) &&
                        tokens.identifier(position + 1) != facts.name &&
                        !at(PreprocessingOpOrPunc::ColonColon, 2) &&
                        !at(PreprocessingOpOrPunc::LeftParenthesis, 2) &&
                        !at(PreprocessingOpOrPunc::Less, 2) &&
                        !declared_for_member(facts,
                                             tokens.identifier(position + 1)) &&
                        undeclared_for_certain(tokens.identifier(position + 1),
                                               true)) {
                        failure = failed_with;
                        return {};
                    }
                    break;
                }
            }
            if (facts.first == Derivation::None) {
                facts.first = Derivation::Function;
                facts.placeholder_parameter =
                    tree[clause].facts.has(SyntaxFact::PlaceholderParameter);
            }
        } else {
            break;
        }
        suffixes++;
    }
    if (!head && !suffixes)
        return 0; /* noptr-abstract-declarator_opt: nothing */
    if (!suffixes && pending.size() == mark + 1) {
        /* declarator-id alone: it passes through */
        return 0;
    }
    SyntaxKind node = SyntaxKind::NoptrDeclarator;
    if (!facts.has_id)
        node = SyntaxKind::NoptrAbstractDeclarator;
    const bool constructor =
        facts.constructor && facts.first == Derivation::Function;
    facts.node =
        finish_node(node, mark, first,
                    SyntaxFacts().with(SyntaxFact::Constructor, constructor));
    return facts.node;
}

/*
 * Whether ( at the current token could start an initializer's ( expression-list )
 * ([dcl.init]/1): not when what follows is a decl-specifier that no
 * expression starts with: a storage-class or function specifier, typedef,
 * a cv-qualifier, or a type keyword or type-name not followed by ( or {
 * ([expr.type.conv]/1: int(1), T{}, T<int>(a.b)).
 */
bool Parser::parenthesis_could_be_initializer()
{
    /* ( ) is no initializer: the expression-list is not optional */
    if (at(PreprocessingOpOrPunc::RightParenthesis, 1))
        return false;
    const Token &t = peek(1);
    StandardKeyword k = keyword_of(t);
    switch (k) {
    case StandardKeyword::Static:
    case StandardKeyword::Extern:
    case StandardKeyword::ThreadLocal:
    case StandardKeyword::Mutable:
    case StandardKeyword::Typedef:
    case StandardKeyword::Inline:
    case StandardKeyword::Constexpr:
    case StandardKeyword::Consteval:
    case StandardKeyword::Constinit:
    case StandardKeyword::Const:
    case StandardKeyword::Volatile:
    case StandardKeyword::Register:
    case StandardKeyword::Friend:
    case StandardKeyword::Virtual:
    case StandardKeyword::Explicit:
        return false;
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
        return at(PreprocessingOpOrPunc::LeftParenthesis, 2) ||
               at(PreprocessingOpOrPunc::LeftBrace, 2);
    default:
        break;
    }
    /* the type-name's tokens: one for an identifier, more for a
       simple-template-id ([temp.names]/1), whose ( or { follows its > */
    unsigned length = 0;
    if (classify_name(1, &length) == NameClass::Type &&
        !nested_name_specifier_follows(1))
        return at(PreprocessingOpOrPunc::LeftParenthesis, 1 + length) ||
               at(PreprocessingOpOrPunc::LeftBrace, 1 + length);
    return true;
}

/*
 *     ptr-operator:
 *         * attribute-specifier-seq_opt cv-qualifier-seq_opt
 *         & attribute-specifier-seq_opt
 *         && attribute-specifier-seq_opt
 *         nested-name-specifier * attribute-specifier-seq_opt cv-qualifier-seq_opt
 *
 * [ext:clang_blocks] a block pointer (clang Language Extensions, Blocks;
 * Darwin's SDK declares functions taking blocks under __BLOCKS__):
 *
 *     ptr-operator:
 *         ^ attribute-specifier-seq_opt cv-qualifier-seq_opt
 */
bool Parser::at_ptr_operator_at(unsigned ahead)
{
    position += ahead;
    bool found = at_ptr_operator();
    position -= ahead;
    return found;
}

bool Parser::at_ptr_operator()
{
    /* a calling convention before the ptr-operator, (__stdcall *) */
    if (extension_keyword_of(peek()) == ExtensionKeyword::Nullability) {
        unsigned skipped = 0;
        while (extension_keyword_of(peek(skipped)) ==
               ExtensionKeyword::Nullability)
            skipped++;
        return at_ptr_operator_at(skipped);
    }
    if (at(PreprocessingOpOrPunc::Star) || at(PreprocessingOpOrPunc::Caret) ||
        at(PreprocessingOpOrPunc::Ampersand) ||
        at(PreprocessingOpOrPunc::AmpersandAmpersand))
        return true;
    /* nested-name-specifier * : the name's '::'s, then '*' */
    unsigned i = 0;
    if (at(PreprocessingOpOrPunc::ColonColon)) {
        i++;
    } else if (at(StandardKeyword::Decltype)) {
        /* decltype-specifier :: */
        i = group_end(1);
        if (!at(PreprocessingOpOrPunc::ColonColon, i))
            return false;
        i++;
    }
    bool any = i > 0;
    /* its components: template_opt identifier or simple-template-id, as in
       type_identity<T>::type::* ([expr.prim.id.qual]) */
    for (;;) {
        unsigned after = i;
        if (any && at(StandardKeyword::Template, after))
            after++;
        if (!at_identifier(after))
            break;
        after++;
        if (at(PreprocessingOpOrPunc::Less, after)) {
            after = angle_group_end(after);
            if (!after)
                break;
        }
        if (!at(PreprocessingOpOrPunc::ColonColon, after))
            break;
        i = after + 1;
        any = true;
    }
    return any && at(PreprocessingOpOrPunc::Star, i);
}

NodeIndex Parser::ptr_operator(Derivation *kind)
{
    size_t mark = begin_node();
    TokenIndex first = position;
    bool qualifiers = true;
    if (at(PreprocessingOpOrPunc::Star) || at(PreprocessingOpOrPunc::Caret)) {
        *kind = Derivation::Pointer;
        add_token();
    } else if (at(PreprocessingOpOrPunc::Ampersand) ||
               at(PreprocessingOpOrPunc::AmpersandAmpersand)) {
        *kind = Derivation::Reference;
        add_token();
        qualifiers = false;
    } else {
        ScopeIndex scope = 0;
        bool known = false;
        nested_name_specifier(&scope, &known);
        if (failed())
            return 0;
        if (!accept(PreprocessingOpOrPunc::Star))
            return expected("'*' after the nested-name-specifier", "dcl.mptr");
        *kind = Derivation::MemberPointer;
    }
    attribute_specifier_seq(true);
    if (failed())
        return 0;
    if (!qualifiers) {
        /* [ext:gnu_restrict] a restricted reference, T &__restrict__ r */
        while (accept(ExtensionKeyword::Restrict))
            ;
    } else {
        cv_qualifier_seq();
        /* [ext:clang_ptrauth_qualifier] one among them */
        while (at_gnu_attribute() || at_ptrauth_qualifier()) {
            if (at_gnu_attribute())
                gnu_attribute_specifier();
            else
                clang_ptrauth_qualifier();
            if (failed())
                return 0;
            cv_qualifier_seq();
        }
    }
    bool star = position == first + 1 && *kind == Derivation::Pointer &&
                is_operator(tokens[first], PreprocessingOpOrPunc::Star);
    return finish_node(SyntaxKind::PtrOperator, mark, first,
                       SyntaxFacts().with(SyntaxFact::Plain, star));
}

/*
 *     cv-qualifier-seq:
 *         cv-qualifier cv-qualifier-seq_opt
 *
 *     cv-qualifier:
 *         const
 *         volatile
 *
 * [ext:gnu_restrict] C99's restrict in C++ (GCC manual 7.3, Restricting
 * Pointer Aliasing):
 *
 *     cv-qualifier:
 *         __restrict
 *         __restrict__
 *
 * [ext:clang_nullability] (clang Language Extensions, Nullability):
 *
 *     cv-qualifier:
 *         _Nonnull
 *         _Nullable
 *         _Nullable_result
 *         _Null_unspecified
 *
 * [ext:clang_atomic] (C11's _Atomic as a qualifier after the *):
 *
 *     cv-qualifier:
 *         _Atomic
 *
 * [ext:microsoft_unaligned]:
 *
 *     cv-qualifier:
 *         __unaligned
 */
NodeIndex Parser::cv_qualifier_seq()
{
    size_t mark = begin_node();
    TokenIndex first = position;
    while (accept(StandardKeyword::Const) ||
           accept(StandardKeyword::Volatile) ||
           accept(ExtensionKeyword::Restrict) ||
           accept(ExtensionKeyword::Unaligned) ||
           accept(ExtensionKeyword::Nullability) ||
           (!at(PreprocessingOpOrPunc::LeftParenthesis, 1) &&
            accept(ExtensionKeyword::Atomic)))
        ;
    if (position == first)
        return 0;
    if (position == first + 1)
        return 0; /* one cv-qualifier passes through */
    return finish_node(SyntaxKind::CvQualifierSeq, mark, first);
}

/* whether the specifiers parsed right before the declarator that starts at
   `first`, `pending` from `mark`, have the word auto */
bool Parser::after_placeholder(size_t mark, TokenIndex first) const
{
    if (!mark)
        return true;
    const SyntaxChild before = pending[mark - 1];
    TokenIndex from = first - 1;
    if (!before.is_token())
        from = tree[before.node()].first_token;
    bool found = false;
    for (TokenIndex i = from; i < first; i++)
        found = found || keyword_of(tokens[i]) == StandardKeyword::Auto;
    return found;
}

/*
 *     trailing-return-type:
 *         -> type-id
 */
NodeIndex Parser::trailing_return_type()
{
    size_t mark = begin_node();
    TokenIndex first = position;
    add_token();
    {
        /* [temp.res]/5: a type-id-only context */
        FlagSet only(type_id_only, true);
        type_id();
    }
    if (failed())
        return 0;
    return finish_node(SyntaxKind::TrailingReturnType, mark, first);
}

} // namespace cplusplus

} // extern "C++"
