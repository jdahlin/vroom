/*
 * member-declaration.cpp: [class.mem] Class members, the member-specification
 * of a class-specifier ([class.pre]: class-head { member-specification_opt }).
 *
 *     member-specification:
 *         member-declaration member-specification_opt
 *         access-specifier : member-specification_opt
 *
 *     member-declaration:
 *         attribute-specifier-seq_opt decl-specifier-seq_opt member-declarator-list_opt ;
 *         function-definition
 *         using-declaration
 *         using-enum-declaration
 *         static_assert-declaration
 *         template-declaration
 *         explicit-specialization
 *         deduction-guide
 *         alias-declaration
 *         opaque-enum-declaration
 *         empty-declaration
 *
 *     member-declarator-list:
 *         member-declarator
 *         member-declarator-list , member-declarator
 *
 * [class.mem]/6: "A complete-class context of a class is a function body,
 * default argument, noexcept-specifier, or default member initializer
 * within the member-specification of the class. [Note: A complete-class
 * context of a nested class is also a complete-class context of any
 * enclosing class, if the nested class is defined within the
 * member-specification of the enclosing class. — end note]"  /7: "the
 * class is regarded as complete within its complete-class contexts".  So a
 * member function's body may name a member declared after it, and what the
 * name is (a type or not) decides how the body parses.  The
 * member-specification is read twice: the first time only for the names
 * its member-declarations declare, the complete-class contexts skipped as
 * their tokens and the pass then undone; the second time in full, with
 * those names found in the complete-class contexts (declared_names'
 * complete region).  A nested class's body is skipped in its enclosing
 * class's first pass, so each member-specification is read twice, not once
 * per enclosing class.
 */
module;

#include <array>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

module cplusplus;

import :internal;

extern "C++" {

namespace cplusplus
{

namespace
{

/* the token at tokens[ahead] is the integer-literal 0, spelled so: the
   pure-specifier's '0' is that token, not any literal whose value is 0 */
bool spelled_zero(Parser &p, unsigned ahead)
{
    if (p.peek(ahead).literal != LiteralKind::IntegerLiteral)
        return false;
    OwnedBuffer spelling;
    p.tokens.spelling(p.position + ahead, spelling.get());
    return spelling.size() == 1 && spelling.data()[0] == '0';
}

bool is_access_specifier(StandardKeyword k)
{
    return k == StandardKeyword::Private || k == StandardKeyword::Protected ||
           k == StandardKeyword::Public;
}

} // namespace

/*
 * [lex.name]/2: "The identifiers in Table 4 have a special meaning when
 * appearing in a certain context. When referred to in the grammar, these
 * identifiers are used explicitly rather than using the identifier grammar
 * production."  Table 4: final, import, module, override.
 */
bool Parser::at_word(const char *word, unsigned ahead)
{
    if (!at_identifier(ahead))
        return false;
    OwnedBuffer spelling;
    tokens.spelling(position + ahead, spelling.get());
    size_t n = strlen(word);
    return spelling.size() == n && !memcmp(spelling.data(), word, n);
}

/* whether the current token, a keyword too, is spelled word */
bool Parser::spelled(const char *word)
{
    OwnedBuffer spelling;
    tokens.spelling(position, spelling.get());
    size_t n = strlen(word);
    return spelling.size() == n && !memcmp(spelling.data(), word, n);
}

/*
 *     virt-specifier:
 *         override
 *         final
 */
bool Parser::at_virt_specifier(unsigned ahead)
{
    if (at_word("override", ahead) || at_word("final", ahead) ||
        at_word("__final", ahead)) /* ([impl.clang]: GCC's final) */
        return true;
    /* [impl.clang] Microsoft's sealed, final's spelling there */
    const ImplementationDefinedBehavior &b = tokens.files.behavior;
    return (b.microsoft_extensions || b.microsoft_compatibility) &&
           at_word("sealed", ahead);
}

/* the current token is override or final (clang: an extension before C++11) */
void Parser::virt_specifier_extension()
{
    if (!later_edition_extension(LanguageFeature::OverrideControl, position))
        return;
    const char *spelled = "final";
    if (at_word("override"))
        spelled = "override";
    diagnostics.issue(DiagnosticId::ExtOverrideControlKeyword,
                      tokens.location(position))
        << spelled;
}

/*
 *     virt-specifier-seq:
 *         virt-specifier
 *         virt-specifier-seq virt-specifier
 *
 * [ext:gnu_attributes] GCC takes attributes after the virt-specifier-seq
 * too (Clang's thread-safety annotations are written there); they are
 * kept in the virt-specifier-seq node.
 *
 * One virt-specifier alone passes through as its token.  N3272 (C++11); before
 * it they are clang's extension ([ext:clang_later_edition_features]).
 */
NodeIndex Parser::virt_specifier_seq()
{
    if (!at_virt_specifier())
        return 0;
    size_t mark = begin_node();
    TokenIndex first = position;
    /* [class.mem]/14: "A virt-specifier-seq shall contain at most one of
       each virt-specifier." */
    bool seen_override = false, seen_final = false;
    while (at_virt_specifier()) {
        bool *seen = &seen_final;
        if (at_word("override"))
            seen = &seen_override;
        if (*seen)
            return violates("each virt-specifier at most once", "class.mem",
                            position);
        *seen = true;
        virt_specifier_extension();
        add_token();
    }
    bool attributes = at_gnu_attribute();
    while (at_gnu_attribute()) {
        gnu_attribute_specifier();
        if (failed())
            return 0;
    }
    if (!attributes && position == first + 1)
        return 0;
    return finish_node(SyntaxKind::VirtSpecifierSeq, mark, first);
}

/*
 * The tokens of a '<' ... '>' ahead, 0 when there is none: a constructor's
 * name with its class's template arguments, X<T>(int) ([class.ctor]/1,
 * until C++20).
 */
unsigned Parser::template_id_length(unsigned ahead)
{
    if (!at(PreprocessingOpOrPunc::Less, ahead))
        return 0;
    unsigned depth = 0, i = ahead;
    for (; !tokens.at_end(position + i) &&
           !at(PreprocessingOpOrPunc::Semicolon, i) &&
           !at(PreprocessingOpOrPunc::LeftBrace, i) &&
           !at(PreprocessingOpOrPunc::RightParenthesis, i) &&
           !at(PreprocessingOpOrPunc::RightBracket, i);
         i++) {
        if (at(PreprocessingOpOrPunc::LeftParenthesis, i)) {
            const unsigned after = group_end(i);
            if (after <= i)
                return 0;
            i = after - 1;
        } else if (at(PreprocessingOpOrPunc::Less, i)) {
            /* (a template's list opens after its name; after anything
               else < compares) */
            if (i == ahead ||
                tokens[position + i - 1].kind == TokenKind::Identifier)
                depth++;
        } else if (at(PreprocessingOpOrPunc::Greater, i)) {
            if (!--depth)
                return i + 1 - ahead;
        } else if (at(PreprocessingOpOrPunc::GreaterGreater, i)) {
            /* [temp.names]/4: two closers */
            if (depth <= 2) {
                if (depth != 2)
                    return 0;
                return i + 1 - ahead;
            }
            depth -= 2;
        }
    }
    return 0;
}

/*
 * [class.ctor]/1: a constructor is declared by "a function declarator
 * ([dcl.fct]) of the form ptr-declarator ( parameter-declaration-clause )
 * noexcept-specifier_opt attribute-specifier-seq_opt where the
 * ptr-declarator consists solely of an id-expression, an optional
 * attribute-specifier-seq, and optional surrounding parentheses, and the
 * id-expression has one of the following forms: ... in a
 * member-declaration that belongs to the member-specification of a class
 * or class template but is not a friend declaration, the id-expression is
 * the injected-class-name of the immediately-enclosing entity".  So the
 * class's name before ( is the declarator-id when what the parentheses
 * hold can be a parameter-declaration-clause; S (*p) and S (x), with x
 * declared and no type, declare a member of type S.
 */
bool Parser::constructor_parameters_follow(unsigned ahead)
{
    /* noptr-declarator: declarator-id attribute-specifier-seq_opt
       ([dcl.decl]/4): the attributes appertain to the constructor */
    while (at_attribute_specifier(ahead)) {
        unsigned after = 0;
        if (at(PreprocessingOpOrPunc::LeftBracket, ahead))
            after = group_end(ahead);
        else
            after = group_end(ahead + 1); /* alignas ( ... ) */
        if (after <= ahead + 1)
            return false;
        ahead = after;
    }
    if (!at(PreprocessingOpOrPunc::LeftParenthesis, ahead))
        return false;
    /* (S (f)(int): a second parameter list after the parentheses makes
       them the declarator's, not a constructor's parameters, whose
       function type no function suffix may follow) */
    unsigned after = group_end(ahead);
    if (after > ahead && at(PreprocessingOpOrPunc::LeftParenthesis, after))
        return false;
    /* (C (T::*x)[3]: an array bound follows the declarator's parentheses;
       "[[" begins a constructor's attributes) */
    if (after > ahead && at(PreprocessingOpOrPunc::LeftBracket, after) &&
        !at(PreprocessingOpOrPunc::LeftBracket, after + 1))
        return false;
    if (at(PreprocessingOpOrPunc::RightParenthesis, ahead + 1) ||
        at(PreprocessingOpOrPunc::Ellipsis, ahead + 1) ||
        at_attribute_specifier(ahead + 1))
        return true;
    position += ahead + 1;
    bool specifier = at_decl_specifier(true);
    position -= ahead + 1;
    if (specifier || !parameters_implicit_typename)
        return specifier;
    /* [temp.res]/5: a member-declaration's parameter may be a qualified
       name without typename (T::type x): no member of a class is declared
       with a qualified declarator-id, so these are parameters, unless the
       chain ends in "::" (C::*, a pointer to member) */
    unsigned i = ahead + 1;
    bool qualified = false;
    while (peek(i).kind == TokenKind::Identifier &&
           at(PreprocessingOpOrPunc::ColonColon, i + 1)) {
        qualified = true;
        i += 2;
    }
    return qualified && peek(i).kind == TokenKind::Identifier;
}

/*
 * class-head { member-specification_opt }, from the '{'.
 * [basic.scope.pdecl]/8: "The point of declaration for an
 * injected-class-name ([class.pre]) is immediately following the opening
 * brace of the class definition."  [class.pre]/2: "The class-name is also
 * bound in the scope of the class (template) itself; this is known as the
 * injected-class-name."
 */
NodeIndex Parser::class_body(uint32_t name, ScopeIndex region,
                             bool specialization)
{
    /* [class.union.anon]/1: the members of an unnamed class that declares
       nothing else (an anonymous union, clang's anonymous struct) are
       names of the enclosing class, which a mem-initializer-id or a
       member function's body before it may use: read in the first pass */
    bool anonymous_members =
        !name && at(PreprocessingOpOrPunc::Semicolon, group_end(0));
    if (collecting_members && !deferring && !anonymous_members) {
        /* a nested class in its enclosing class's first pass: read in full
           with the enclosing class.  Its member names are collected all
           the same: a member function body before it may name them
           ([class.mem]/6, the complete-class context) */
        if (name) {
            TentativeParse names_only(*this);
            ScopeIndex outer = names.current();
            add_token(); /* { */
            names.reenter(region);
            names.declare(name, NameKind::TypeName, region);
            uint32_t enclosing_class = member_class_name;
            member_class_name = name;
            enclosing_braces++;
            member_specification();
            enclosing_braces--;
            member_class_name = enclosing_class;
            names.set_complete(region, names.snapshot(region));
            names.reenter(outer);
        }
        return unparsed_group();
    }
    add_token(); /* { */
    ScopeIndex outer = names.current();
    /* [temp.local]/1: a class template's injected-class-name is a
       template-name, or a type-name without template arguments; a
       specialization's, O<true>, is the template's too */
    NameKind injected = NameKind::TypeName;
    if (name && (specialization ||
                 declared_kind(NameKind::TypeName) == NameKind::TemplateName))
        injected = NameKind::TemplateName;
    names.reenter(region);
    if (name)
        names.declare(name, injected, region);
    uint32_t enclosing_class = member_class_name;
    member_class_name = name;
    enclosing_braces++;
    if (!class_body_once(name, region, injected)) {
        ScopeIndex complete = 0;
        {
            TentativeParse first_pass(*this);
            FlagSet collecting(collecting_members, true);
            FlagSet again(deferring, false);
            member_specification();
            complete = names.snapshot(region);
        }
        names.set_complete(region, complete);
        FlagSet again(deferring, false);
        FlagSet reading(collecting_members, false);
        member_specification();
    }
    enclosing_braces--;
    member_class_name = enclosing_class;
    names.reenter(outer);
    if (failed())
        return 0;
    if (!accept(PreprocessingOpOrPunc::RightBrace))
        return expected("'}' to end the member-specification", "class.pre");
    return 0;
}

void Parser::defer(DeferredKind kind, NodeIndex node, TokenIndex first,
                   bool has_parameters, ScopeIndex parameters)
{
    const size_t heads = deferred_heads.size();
    for (ScopeIndex head : names.template_parameters_in_effect)
        deferred_heads.append(head);
    deferred.append({.kind = kind,
                     .implicit_typename = parameters_implicit_typename,
                     .member_declarator = member_declarator_context,
                     .explicit_object = explicit_object_ok,
                     .node = node,
                     .first = first,
                     .end = position,
                     .scope = names.current(),
                     .parameters = parameters,
                     .has_parameters = has_parameters,
                     .member_class_name = member_class_name,
                     .enclosing_braces = enclosing_braces,
                     .complete_contexts = names.complete_contexts,
                     .declarations = names.declaration_count(names.current()),
                     .template_scope = template_scope,
                     .heads = heads,
                     .head_count = deferred_heads.size() - heads});
}

/* a member's initializer in the first pass over its class, or left for
   parse_deferred as one node */
void Parser::skipped_initializer()
{
    const size_t mark = pending.size();
    const TokenIndex first = position;
    const size_t nodes = tree.size();
    if (at(PreprocessingOpOrPunc::LeftBrace)) {
        unparsed_group();
    } else {
        add_token();
        static constexpr auto stops = std::to_array<PreprocessingOpOrPunc>(
            {PreprocessingOpOrPunc::Comma, PreprocessingOpOrPunc::Semicolon});
        unparsed_until(stops.data(), 2);
    }
    if (deferring && !failed()) {
        pending.resize(mark);
        tree.truncate(nodes);
        NodeIndex n = tree.make(SyntaxKind::Unparsed, {}, first, position);
        add(n);
        defer(DeferredKind::Initializer, n, first);
    }
}

/* [class.mem]/6: the complete-class context d left unread, read in place of
   its Unparsed node */
bool Parser::parse_deferred(const Deferred &d)
{
    position = d.first;
    names.reenter(d.scope);
    member_class_name = d.member_class_name;
    enclosing_braces = d.enclosing_braces;
    names.complete_contexts = d.complete_contexts;
    template_scope = d.template_scope;
    FlagSet implicit(parameters_implicit_typename, d.implicit_typename);
    FlagSet declarator(member_declarator_context, d.member_declarator);
    FlagSet object(explicit_object_ok, d.explicit_object);
    size_t mark = pending.size();
    switch (d.kind) {
    case DeferredKind::FunctionBody: {
        DeclaratorFacts facts;
        facts.has_parameters = d.has_parameters;
        facts.parameters = d.parameters;
        function_body(facts, true);
        break;
    }
    case DeferredKind::DefaultArgument: {
        /* [basic.scope.pdecl]: a later parameter is not declared here, so
           one that the argument names needs the two passes */
        for (TokenIndex t = d.first; t.index() < d.end.index(); ++t) {
            const uint32_t name = tokens.identifier(t);
            if (name && names.declared_since(d.scope, d.declarations, name))
                return false;
        }
        CompleteClassContext context(names);
        initializer_clause();
        break;
    }
    case DeferredKind::Initializer: {
        CompleteClassContext context(names);
        initializer();
        break;
    }
    case DeferredKind::TypeIdList:
        return false;
    case DeferredKind::NoexceptOperand: {
        CompleteClassContext context(names);
        constant_expression();
        break;
    }
    }
    if (failed() || position != d.end || pending.size() != mark + 1)
        return false;
    /* (a function-body's own Unparsed child stays in the FunctionBody node
       left behind) */
    tree.replace_unparsed(d.node, pending.back());
    pending.resize(mark);
    return true;
}

/*
 * The member-specification parsed once: [class.mem]/6's complete-class
 * contexts are skipped, and parsed when the outermost class closes and
 * every name is declared.  Anything wrong, or worth a message, rewinds:
 * the caller's two passes then say it.
 */
bool Parser::class_body_once(uint32_t name, ScopeIndex region,
                             NameKind injected)
{
    if (collecting_members && !deferring)
        return false;
    const bool outermost = !deferring;
    const size_t messages = diagnostics.messages.size();
    const size_t queued = deferred.size();
    const size_t queued_heads = deferred_heads.size();
    if (!outermost) {
        member_specification();
        names.set_complete(region, names.snapshot(region));
        return true;
    }
    TentativeParse once(*this);
    /* a member that recovered, perhaps silently, is kept as its tokens */
    const size_t unparsed = tree.count(SyntaxKind::Unparsed);
    const size_t erroneous = tree.count(SyntaxKind::Erroneous);
    {
        FlagSet defers(deferring, true);
        FlagSet skips(collecting_members, true);
        member_specification();
        names.set_complete(region, names.snapshot(region));
    }
    bool good = !failed() && diagnostics.messages.size() == messages &&
                at(PreprocessingOpOrPunc::RightBrace) &&
                tree.count(SyntaxKind::Unparsed) - unparsed ==
                    deferred.size() - queued &&
                tree.count(SyntaxKind::Erroneous) == erroneous;
    const TokenIndex close = position;
    const ScopeIndex inside = names.current();
    const uint32_t class_name = member_class_name;
    const unsigned braces = enclosing_braces;
    const unsigned contexts = names.complete_contexts;
    const Optional<ScopeIndex> templates = template_scope;
    for (size_t i = queued; good && i < deferred.size(); i++) {
        /* (a copy: a class local to the body queues parts of its own) */
        const Deferred d = deferred[i];
        FlagSet reading(collecting_members, false);
        /* ([temp.local]/8: those of a template defined in the class by a
           qualified name ended with it) */
        const size_t around = names.template_parameters_in_effect.size();
        for (size_t head = around; head < d.head_count; head++)
            names.push_template_parameters(deferred_heads[d.heads + head]);
        good = parse_deferred(d) && diagnostics.messages.size() == messages;
        while (names.template_parameters_in_effect.size() > around)
            names.pop_template_parameters();
    }
    good = good && tree.count(SyntaxKind::Unparsed) == unparsed;
    position = close;
    names.reenter(inside);
    member_class_name = class_name;
    enclosing_braces = braces;
    names.complete_contexts = contexts;
    template_scope = templates;
    deferred.resize(queued);
    deferred_heads.resize(queued_heads);
    if (good)
        once.commit();
    return good;
}

/*
 * member-specification_opt, to the class's '}': each member-declaration
 * recovers as a declaration does ([intro.compliance]/2.2).
 *
 *     access-specifier:
 *         private
 *         protected
 *         public
 */
NodeIndex Parser::member_specification()
{
    size_t mark = begin_node();
    TokenIndex first = position;
    while (!at_end() && !at(PreprocessingOpOrPunc::RightBrace)) {
        if (is_access_specifier(keyword_of(peek())) &&
            at(PreprocessingOpOrPunc::Colon, 1)) {
            add_token();
            add_token();
            continue;
        }
        TokenIndex before = position;
        member_declaration();
        if (position == before)
            add_token(); /* nothing recovered: no progress otherwise */
    }
    if (position == first)
        return 0;
    return finish_node(SyntaxKind::MemberSpecification, mark, first);
}

NodeIndex Parser::member_declaration()
{
    return recover_declaration(&Parser::member_declaration_alternative);
}

/* [ext:clang_later_edition_features] C++26's friend-type-declaration
   (P2893R3), after its first decl-specifier-seq:
 *
 *     clang-friend-type-declaration:
 *         clang-friend-type-specifier-list ;
 *
 *     clang-friend-type-specifier-list:
 *         decl-specifier-seq ..._opt
 *         clang-friend-type-specifier-list , decl-specifier-seq ..._opt
 */
NodeIndex Parser::clang_friend_type_declaration(size_t mark, TokenIndex first)
{
    accept(PreprocessingOpOrPunc::Ellipsis);
    while (accept(PreprocessingOpOrPunc::Comma)) {
        DeclSpecifierFacts specifiers;
        specifiers.implicit_typename = typename_implied();
        decl_specifier_seq(specifiers, false);
        if (failed())
            return 0;
        if (!specifiers.node)
            return violates("a type-specifier in all declarations", "dcl.type",
                            position);
        accept(PreprocessingOpOrPunc::Ellipsis);
    }
    if (!accept(PreprocessingOpOrPunc::Semicolon))
        return expected("';' after a friend declaration", "class.friend");
    return finish_node(SyntaxKind::ClangFriendTypeDeclaration, mark, first);
}

/*
 * Which alternative of member-declaration the tokens are, by their first
 * ones.  template-declaration, explicit-specialization and deduction-guide
 * are P7's.
 */
NodeIndex Parser::member_declaration_alternative()
{
    if (at(ExtensionKeyword::Extension)) /* [ext.gnu] */
        return gnu_extension_prefixed(&Parser::member_declaration_alternative);
    /* [temp.res]/5: "a parameter-declaration in a member-declaration,
       unless that parameter-declaration appears in a default argument" */
    FlagSet implicit(parameters_implicit_typename, true);
    size_t mark = begin_node();
    TokenIndex first = position;
    if (at(PreprocessingOpOrPunc::Semicolon)) {
        add_token();
        return finish_node(SyntaxKind::EmptyDeclaration, mark, first);
    }
    NodeIndex shared = 0;
    if (shared_declaration_alternative(&shared))
        return shared;
    if (at(StandardKeyword::Template))
        return template_declaration(&Parser::member_declaration_alternative);
    if (deduction_guide_follows())
        return deduction_guide();
    /* [module.interface]/1: "An export-declaration shall appear only at
       namespace scope" */
    if (at(StandardKeyword::Export))
        return violates("an export-declaration only at namespace scope",
                        "module.interface", position);
    unsigned after_attributes = attribute_specifier_seq_end(0);
    if (after_attributes && at(StandardKeyword::Using, after_attributes))
        return attributed_using_declaration(after_attributes);

    /* [ext:clang_access_declarations] "using-declaration:
       using-declarator ;": C++03's access declaration, a qualified-id
       alone (from C++11 none: the analysis rejects the declaration
       without decl-specifiers, as clang does) */
    if (tokens.files.behavior.edition < StandardEdition::Cplusplus11 &&
        ((at_identifier() && at(PreprocessingOpOrPunc::ColonColon, 1)) ||
         (at_identifier() && template_id_length(1) &&
          at(PreprocessingOpOrPunc::ColonColon, 1 + template_id_length(1))) ||
         at(PreprocessingOpOrPunc::ColonColon))) {
        TentativeParse attempt(*this);
        using_declarator();
        if (!failed() && at(PreprocessingOpOrPunc::Semicolon)) {
            attempt.commit();
            add_token();
            return finish_node(SyntaxKind::UsingDeclaration, mark, first);
        }
    }

    /* attribute-specifier-seq_opt decl-specifier-seq_opt
       member-declarator-list_opt ; and function-definition */
    TokenIndex attributes_at = position;
    NodeIndex attributes = attribute_specifier_seq();
    if (failed())
        return 0;
    DeclSpecifierFacts specifiers;
    specifiers.constructor_name = member_class_name;
    /* [temp.res]/5: "a decl-specifier of the decl-specifier-seq of a
       member-declaration" */
    specifiers.implicit_typename = typename_implied();
    decl_specifier_seq(specifiers, false);
    if (failed())
        return 0;
    /* [class.mem]/12: "The decl-specifier-seq may be omitted in
       constructor, destructor, and conversion function declarations only":
       a declarator-id that is an identifier is the class's name */
    if (!specifiers.node && at_identifier() &&
        !at(PreprocessingOpOrPunc::ColonColon, 1) &&
        tokens.identifier(position) != member_class_name)
        return violates("a decl-specifier-seq, omitted only by a "
                        "constructor, destructor or conversion function",
                        "class.mem", position);
    if (specifiers.friend_ && (at(PreprocessingOpOrPunc::Comma) ||
                               at(PreprocessingOpOrPunc::Ellipsis)))
        return clang_friend_type_declaration(mark, first);
    if (at(PreprocessingOpOrPunc::Semicolon)) {
        /* [dcl.type.elab]/1: an elaborated-type-specifier alone only as
           class-key attribute-specifier-seq_opt identifier ;, or in a
           friend declaration */
        if (specifiers.elaborated && specifiers.count == 1 &&
            !specifiers.elaborated_declaring_form && !explicit_declaration)
            return violates("an elaborated-type-specifier alone only as "
                            "class-key attribute-specifier-seq_opt "
                            "identifier ;",
                            "dcl.type.elab", specifiers.elaborated_at);
        add_token();
        return finish_node(SyntaxKind::MemberDeclaration, mark, first);
    }
    size_t list_mark = begin_node();
    TokenIndex list_first = position;
    bool definition = false;
    bool placeholder_parameter = false;
    if (template_declarator_violates(specifiers, true))
        return 0;
    member_declarator(specifiers, list_mark, list_first, true, &definition,
                      placeholder_parameter);
    if (failed())
        return 0;
    if (definition)
        return finish_node(SyntaxKind::FunctionDefinition, mark, first,
                           SyntaxFacts().with(SyntaxFact::PlaceholderParameter,
                                              placeholder_parameter));
    /* [dcl.attr.grammar]/5: "If an attribute-specifier-seq appertains to a
       friend declaration ([class.friend]), that declaration shall be a
       definition."  [ext:gnu_attributes] GCC's attributes are allowed there
       (libc++'s _LIBCPP_HIDE_FROM_ABI friend noop_coroutine) */
    if (attributes && specifiers.friend_ &&
        !only_gnu_attributes(tree, attributes))
        return violates("attributes of a friend declaration only on a "
                        "definition",
                        "dcl.attr.grammar", attributes_at);
    unsigned count = 1;
    while (accept(PreprocessingOpOrPunc::Comma)) {
        if (template_declarator_violates(specifiers, false))
            return 0;
        member_declarator(specifiers, begin_node(), position, false,
                          &definition, placeholder_parameter);
        if (failed())
            return 0;
        count++;
    }
    if (count > 1)
        finish_node(SyntaxKind::MemberDeclaratorList, list_mark, list_first);
    if (!accept(PreprocessingOpOrPunc::Semicolon))
        return expected("';' after the member-declaration", "class.mem");
    return finish_node(SyntaxKind::MemberDeclaration, mark, first,
                       SyntaxFacts().with(SyntaxFact::PlaceholderParameter,
                                          placeholder_parameter));
}

/*
 *     member-declarator:
 *         declarator virt-specifier-seq_opt pure-specifier_opt
 *         declarator requires-clause
 *         declarator brace-or-equal-initializer_opt
 *         identifier_opt attribute-specifier-seq_opt : constant-expression brace-or-equal-initializer_opt
 *
 *     pure-specifier:
 *         = 0
 *
 * and, for the first declarator, function-definition ([dcl.fct.def.general]):
 *
 *     function-definition:
 *         attribute-specifier-seq_opt decl-specifier-seq_opt declarator virt-specifier-seq_opt function-body
 *
 * *definition: it was a function-definition, whose parts are left pending
 * for the caller's node.  [class.bit]/1: in a bit-field's member-declarator
 * "The constant-expression ... is parsed as the longest sequence of tokens
 * that could syntactically form a constant-expression" ([class.mem]/10:
 * true ? 8 : a = 42 has no brace-or-equal-initializer).  The
 * requires-clause is P7's.  [basic.scope.pdecl]/1: a member is declared
 * after its declarator, before its initializer.  placeholder_parameter is
 * set when it declares an abbreviated function template ([dcl.fct]/18).
 */
NodeIndex Parser::member_declarator(const DeclSpecifierFacts &specifiers,
                                    size_t mark, TokenIndex first,
                                    bool first_one, bool *definition,
                                    bool &placeholder_parameter)
{
    unsigned after_name = 0;
    if (at_identifier()) {
        after_name = attribute_specifier_seq_end(1);
        if (!after_name)
            after_name = 1;
    }
    if (at(PreprocessingOpOrPunc::Colon, after_name)) {
        /* a bit-field */
        if (after_name) {
            if (!specifiers.friend_)
                names.declare(tokens.identifier(position), NameKind::Other);
            add_token();
            attribute_specifier_seq();
            if (failed())
                return 0;
        }
        add_token(); /* : */
        constant_expression();
        if (failed())
            return 0;
        /* [ext:gnu_attributes] clang takes GCC's after the width too */
        if (extension_keyword_of(peek(0)) == ExtensionKeyword::Attribute)
            attribute_specifier_seq();
        if (failed())
            return 0;
        if (at(PreprocessingOpOrPunc::Equal) ||
            at(PreprocessingOpOrPunc::LeftBrace)) {
            /* P0683R1 (C++20); before it [ext.clang] clang's extension */
            if (!tokens.files.behavior.has(
                    LanguageFeature::BitFieldDefaultMemberInitializers))
                return beyond_this_step();
            if (collecting_members) {
                skipped_initializer();
            } else {
                CompleteClassContext context(names);
                initializer();
            }
            if (failed())
                return 0;
        }
        return finish_node(SyntaxKind::MemberDeclarator, mark, first);
    }

    DeclaratorFacts facts;
    facts.typeless = !specifiers.has_defining_type_specifier;
    {
        FlagSet context(member_declarator_context, true);
        declarator(DeclaratorForm::Concrete, facts);
    }
    if (failed())
        return 0;
    /* a friend declaration declares no member ([class.friend]/1: "A friend
       of a class is a function or class that is given permission to name
       the private and protected members of the class") */
    /* a constructor's declarator-id is the injected-class-name, which
       it does not redeclare ([class.ctor]/1) */
    if (facts.name && !facts.qualified_id && !specifiers.friend_ &&
        facts.name != member_class_name)
        declare_declarator(specifiers, facts);
    bool function = facts.first == Derivation::Function;
    if (function && specifiers.auto_type)
        return auto_type_misplaced(specifiers.auto_type);
    placeholder_parameter =
        placeholder_parameter || facts.placeholder_parameter;
    if (facts.name && specifiers.friend_ && function)
        friend_names.append(facts.name);
    bool virt = false;
    bool constrained = false;
    /* [class.mem]/1: member-declarator: declarator requires-clause */
    /* a requires-clause after a member that is no function: clang's
       error is semantic, [dcl.decl]/3 */
    if (at(StandardKeyword::Requires)) {
        /* [basic.scope.param]/1: the parameters are in scope in a trailing
           requires-clause, as in the trailing-return-type */
        ScopeIndex outside_parameters = names.current();
        if (facts.has_parameters)
            names.reenter(facts.parameters);
        requires_clause();
        if (facts.has_parameters)
            names.reenter(outside_parameters);
        if (failed())
            return 0;
        /* (of one of several, its own) */
        constrained = !first_one || at(PreprocessingOpOrPunc::Comma);
    } else if (function && at_virt_specifier()) {
        virt_specifier_seq();
        if (failed())
            return 0;
        virt = true;
    }
    if (function && first_one &&
        (at(PreprocessingOpOrPunc::LeftBrace) ||
         at(PreprocessingOpOrPunc::Colon) || at(StandardKeyword::Try) ||
         (at(PreprocessingOpOrPunc::Equal) &&
          (at(StandardKeyword::Default, 1) ||
           at(StandardKeyword::Delete, 1))))) {
        if (specifiers.typedef_)
            return violates("no typedef in a function-definition",
                            "dcl.typedef", specifiers.typedef_at);
        function_body(facts, true);
        if (failed())
            return 0;
        *definition = true;
        return 0;
    }
    bool more = virt || constrained;
    if (at(PreprocessingOpOrPunc::Equal) && function &&
        spelled_zero(*this, 1)) {
        size_t pure_mark = begin_node();
        TokenIndex pure_first = position;
        add_token();
        add_token();
        finish_node(SyntaxKind::PureSpecifier, pure_mark, pure_first);
        more = true;
        /* a function body after the pure-specifier is Microsoft's
           extension, P9's */
        const ImplementationDefinedBehavior &b = tokens.files.behavior;
        if (at(PreprocessingOpOrPunc::LeftBrace) &&
            (b.microsoft_extensions || b.microsoft_compatibility))
            return beyond_this_step();
    } else if (!virt && (at(PreprocessingOpOrPunc::Equal) ||
                         at(PreprocessingOpOrPunc::LeftBrace))) {
        /* brace-or-equal-initializer: a default member initializer
           ([class.mem]/9), N2756 (C++11); before it, [class.static.data]/4
           an in-class initializer of a static data member, and of a
           non-static one [ext:clang_later_edition_features] */
        /* [dcl.array]/7: "An array bound may also be omitted when an
           object (but not a non-static data member) of array type is
           initialized": declarator-id [ ] */
        if (!specifiers.static_ && facts.first == Derivation::Array &&
            facts.has_id &&
            is_operator(tokens[facts.id_last + 1],
                        PreprocessingOpOrPunc::LeftBracket) &&
            is_operator(tokens[facts.id_last + 2],
                        PreprocessingOpOrPunc::RightBracket))
            return violates("a non-static data member's array bound",
                            "dcl.array", facts.id_last + 1);
        if (specifiers.static_ && (deferring || !collecting_members)) {
            /* [class.mem.general]: a default member initializer is a
               complete-class context, a static data member's initializer is
               none: what the class declares after it is not found */
            FlagSet reading(collecting_members, false);
            FlagSet again(deferring, false);
            initializer();
        } else if (collecting_members) {
            skipped_initializer();
        } else {
            CompleteClassContext context(names);
            initializer();
        }
        if (failed())
            return 0;
        more = true;
    }
    if (!more)
        return 0; /* the declarator alone passes through */
    return finish_node(SyntaxKind::MemberDeclarator, mark, first);
}

} // namespace cplusplus

} // extern "C++"
