/*
 * simple-declaration.cpp: [dcl.pre] Declarations: preamble.
 *
 *     declaration-seq:
 *         declaration
 *         declaration-seq declaration
 */
#include "../../cplusplus-internal.h"

namespace cplusplus
{

/* declaration-seq, or nothing when there is no declaration (the callers
   have declaration-seq_opt); inside braces it ends at the '}' */
NodeIndex Parser::declaration_seq(bool until_closing_brace)
{
    size_t mark = begin_node();
    TokenIndex first = position;
    while (!at_end()) {
        if (until_closing_brace && at(PreprocessingOpOrPunc::RightBrace))
            break;
        declaration();
    }
    if (position == first)
        return 0;
    return finish_node(SyntaxKind::DeclarationSeq, mark, first);
}
namespace
{

/*
 * Whether tokens [first, end) use grammar a later step of
 * doc/PLAN-cxx-parse.md writes: then a declaration that did not parse is
 * kept as an unparsed node, not reported.  These are templates, modules
 * and the extensions' keywords (P7-P9).
 */
bool uses_later_grammar(Parser &p, TokenIndex first, TokenIndex end,
                        bool statement)
{
    for (TokenIndex i = first; i < end; i++) {
        const Token &t = p.tokens[i];
        switch (p.keyword_of(t)) {
        case StandardKeyword::Asm:
        case StandardKeyword::Extension:
            return true;
        default:
            break;
        }
        /* in a statement a '<' after a name that may be a template's sets
           unknown_name */
        if (!statement && is_operator(t, PreprocessingOpOrPunc::Less))
            return true;
        if (t.kind == TokenKind::Identifier && p.is_reserved(i))
            return true;
    }
    return false;
}
} // namespace

VPRIV bool statement_uses_later_grammar(Parser &p, TokenIndex first,
                                        TokenIndex end)
{
    return uses_later_grammar(p, first, end, true);
}

/* -fcxx-debug-fallbacks: why the tokens from first stay as they are (a
   declaration or a statement), by the failure that stopped their parse */
void Parser::report_fallback(TokenIndex first, const FailureState &failed_with)
{
    if (!debug_fallbacks)
        return;
    const char *why = "expected ";
    const char *in = "", *in_word = "";
    if (failed_with.beyond_step) {
        why = "later step: ";
        in = failed_with.beyond_where;
        in_word = " in ";
    }
    OwnedBuffer spelling;
    tokens.spelling(failed_with.at, spelling.get());
    SourcePosition at = tokens.position(failed_with.at);
    fprintf(stderr, "vcc: declaration at %s:%u:%u: %s%s%s%s at %u:%u `%.*s`\n",
            at.file_name, tokens.position(first).line,
            tokens.position(first).column, why, failed_with.expected, in_word,
            in, at.line, at.column, static_cast<int>(spelling.size()),
            spelling.data());
}

/*
 * [dcl.pre]/1:
 *
 *     declaration:
 *         block-declaration
 *         nodeclspec-function-declaration
 *         function-definition
 *         template-declaration
 *         deduction-guide
 *         explicit-instantiation
 *         explicit-specialization
 *         export-declaration
 *         linkage-specification
 *         namespace-definition
 *         empty-declaration
 *         attribute-declaration
 *         module-import-declaration
 *
 *     block-declaration:
 *         simple-declaration
 *         asm-declaration
 *         namespace-alias-definition
 *         using-declaration
 *         using-enum-declaration
 *         using-directive
 *         static_assert-declaration
 *         alias-declaration
 *         opaque-enum-declaration
 *
 *     empty-declaration:
 *         ;
 *
 *     attribute-declaration:
 *         attribute-specifier-seq ;
 *
 * Which alternative a declaration is follows from its first tokens (after
 * an attribute-specifier-seq, which begins a simple-declaration,
 * nodeclspec-function-declaration, function-definition,
 * attribute-declaration, using-directive or asm-declaration), except for
 * simple-declaration and function-definition, which share their
 * decl-specifier-seq and declarator (block_or_function_declaration).
 *
 * A declaration that does not parse is either erroneous, and its one
 * diagnostic is issued ([intro.compliance]/2.2: "at least one diagnostic
 * message"), or, when it uses grammar a later step writes, kept as its
 * tokens; either way the next declaration starts after its ';' or '}'.
 */
NodeIndex Parser::declaration()
{
    return recover_declaration(&Parser::declaration_alternative);
}

NodeIndex Parser::recover_declaration(NodeIndex (Parser::*alternative)())
{
    TokenIndex first = position;
    FailureState failed_with;
    /* the statements of a function-body recover here or in a statement,
       the member-declarations of a class here: what the enclosing
       declaration noted is restored when this one is done */
    struct RecoveryPoint {
        Parser &p;
        unsigned level;
        bool block_scope, unknown_name, limit;
        explicit RecoveryPoint(Parser &p)
            : p(p), level(p.recovery_level), block_scope(p.block_scope),
              unknown_name(p.unknown_name), limit(p.nesting_limit_exceeded)
        {
            p.block_scope = false;
            p.unknown_name = false;
            p.defined_concept = 0;
            p.nesting_limit_exceeded = false;
            p.declaration_speculations = 0;
            p.speculation_limit_exceeded = false;
        }
        ~RecoveryPoint()
        {
            p.recovery_level = level;
            p.block_scope = block_scope;
            p.unknown_name = unknown_name;
            p.nesting_limit_exceeded = limit;
        }
    } recovery(*this);
    {
        TentativeParse attempt(*this);
        recovery_level = speculation;
        NodeIndex n = (this->*alternative)();
        if (!failed()) {
            attempt.commit();
            return n;
        }
        failed_with = failure;
    }
    bool limit = nesting_limit_exceeded;
    if (limit) {
        /* [implimits]: the declaration nests deeper than this
           implementation parses, which is its diagnostic whatever else a
           tentative parse then found */
        failed_with = FailureState();
        failed_with.failed = true;
        failed_with.at = nesting_limit_at;
        failed_with.expected = "an expression or initializer nested no "
                               "deeper than this implementation's limit";
        if (speculation_limit_exceeded)
            failed_with.expected = "a declaration this implementation "
                                   "parses within its limit of tentative "
                                   "parses";
        speculation_limit_exceeded = false;
        failed_with.subclause = "implimits";
        failed_with.id = DiagnosticId::ParseViolation;
        unknown_name = false;
        nesting_limit_exceeded = false;
    }
    /* the tokens were not a declaration of the grammar written so far */
    report_fallback(first, failed_with);
    /* ([impl.clang]: the ';' ends the declaration too, whatever braces its
       tokens leave open) */
    if (tokens.files.behavior.sema2 && !limit && failed_with.unclosed_list) {
        while (position <= failed_with.at)
            consume();
        diagnostics.issue(failed_with.id, tokens.location(failed_with.at))
            << failed_with.expected << failed_with.subclause;
        NodeIndex n = tree.make(SyntaxKind::Erroneous, {}, first, position);
        add(n);
        return n;
    }
    /* ([impl.clang]: what no declaration starts with is reported beside a
       bracket the rest of it leaves open) */
    bool reported = tokens.files.behavior.sema2 && !limit &&
                    !failed_with.beyond_step && failed_with.at == first &&
                    !is_closing_bracket(tokens[first]);
    if (reported)
        diagnostics.issue(failed_with.id, tokens.location(first))
            << failed_with.expected << failed_with.subclause;
    size_t messages = diagnostics.messages.size();
    NodeIndex n = unparsed_declaration();
    /* a declaration that named something the parser does not know may have
       failed for what the name is (a type, a template): a later step's */
    if (!limit && !failed_with.whatever_the_names &&
        (failed_with.beyond_step ||
         (!tokens.files.behavior.sema2 &&
          (unknown_name ||
           uses_later_grammar(*this, first, position, false))))) {
        /* whatever grammar its tokens are, a declaration ends with ';' or
           with the '}' of its own braces: one that runs into the '}' of
           the region it is in is erroneous in every step (the splitter
           said so) */
        bool runs_into_brace = position > first &&
                               at(PreprocessingOpOrPunc::RightBrace) &&
                               !is_operator(tokens[position - 1],
                                            PreprocessingOpOrPunc::Semicolon) &&
                               !is_operator(tokens[position - 1],
                                            PreprocessingOpOrPunc::RightBrace);
        if (tree[n].kind == SyntaxKind::Erroneous && runs_into_brace)
            return n;
        counters.beyond_step++;
        if (tree[n].kind == SyntaxKind::Erroneous) {
            /* the splitter's bracket diagnostics are about tokens a later
               step reads: not reported yet, and the node is unparsed */
            if (diagnostics.messages.size() > messages) {
                diagnostics.messages.resize(messages);
                diagnostics.error_count--;
            }
            pending.resize(pending.size() - 1);
            tree.truncate(n.index());
            n = tree.make(SyntaxKind::Unparsed, {}, first, position);
            add(n);
        }
        if (tree[n].kind == SyntaxKind::Unparsed) {
            UnparsedReason why;
            why.first = first;
            why.at = failed_with.at;
            why.expected = failed_with.expected;
            why.subclause = failed_with.subclause;
            why.later_step = failed_with.beyond_step;
            unparsed_reasons.append(why);
        }
        return n;
    }
    if (tree[n].kind == SyntaxKind::Unparsed) {
        /* the declaration is erroneous: the splitter found its end, the
           failed parse where it went wrong */
        pending.resize(pending.size() - 1);
        tree.truncate(n.index());
        n = tree.make(SyntaxKind::Erroneous, {}, first, position);
        add(n);
        if (!reported)
            diagnostics.issue(failed_with.id, tokens.location(failed_with.at))
                << failed_with.expected << failed_with.subclause;
        if (defined_concept)
            names.declare(defined_concept, NameKind::ConceptName);
    }
    return n;
}

/* which alternative of declaration the tokens are, by their first ones */
NodeIndex Parser::declaration_alternative()
{
    if (at(ExtensionKeyword::Extension)) /* [ext.gnu] */
        return gnu_extension_prefixed(&Parser::declaration_alternative);
    size_t mark = begin_node();
    NodeIndex n = 0;
    TokenIndex first = position;
    unsigned after_attributes = attribute_specifier_seq_end(0);
    if (after_attributes) {
        if (at(PreprocessingOpOrPunc::Semicolon, after_attributes))
            n = attribute_declaration();
        else if (at(StandardKeyword::Using, after_attributes) &&
                 at(StandardKeyword::Namespace, after_attributes + 1))
            n = using_directive();
        else if (at(StandardKeyword::Asm, after_attributes))
            n = asm_declaration();
        else if (at(StandardKeyword::Extern, after_attributes) &&
                 peek(after_attributes + 1).literal ==
                     LiteralKind::StringLiteral)
            n = linkage_specification();
        else if (at(StandardKeyword::Using, after_attributes))
            n = attributed_using_declaration(after_attributes);
        else if (deduction_guide_follows())
            n = deduction_guide();
        else
            n = block_or_function_declaration();
    } else if (at(PreprocessingOpOrPunc::Semicolon)) {
        add_token();
        n = finish_node(SyntaxKind::EmptyDeclaration, mark, first);
    } else if (at(StandardKeyword::Namespace) ||
               (at(StandardKeyword::Inline) &&
                at(StandardKeyword::Namespace, 1))) {
        if (at_identifier(1) && at(PreprocessingOpOrPunc::Equal, 2))
            n = namespace_alias_definition();
        else
            n = namespace_definition();
    } else if (at(StandardKeyword::Using) &&
               at(StandardKeyword::Namespace, 1)) {
        n = using_directive();
    } else if (shared_declaration_alternative(&n)) {
    } else if (at(StandardKeyword::Asm)) {
        n = asm_declaration();
    } else if (at(StandardKeyword::Extern) &&
               peek(1).literal == LiteralKind::StringLiteral) {
        n = linkage_specification();
    } else if (at_phase4_keyword(PreprocessingTokenKind::ImportKeyword)) {
        n = module_import_declaration();
    } else if (at_phase4_keyword(PreprocessingTokenKind::ModuleKeyword) ||
               at_module_declaration()) {
        /* [basic.link]/2: a module-declaration, a global or private module
           fragment only where translation-unit puts them */
        n = expected("a declaration (a module-declaration only at the start "
                     "of the translation unit)",
                     "basic.link");
    } else if (at(StandardKeyword::Template) ||
               (at(StandardKeyword::Extern) &&
                at(StandardKeyword::Template, 1))) {
        n = template_declaration(&Parser::declaration_alternative);
    } else if (deduction_guide_follows()) {
        n = deduction_guide();
    } else if (at(StandardKeyword::Export)) {
        n = export_declaration();
    } else {
        n = block_or_function_declaration();
    }
    return n;
}

/*
 * [dcl.pre]/1, and [dcl.fct.def.general]/1:
 *
 *     simple-declaration:
 *         decl-specifier-seq init-declarator-list_opt ;
 *         attribute-specifier-seq decl-specifier-seq init-declarator-list ;
 *         attribute-specifier-seq_opt decl-specifier-seq ref-qualifier_opt [ identifier-list ] initializer ;
 *
 *     nodeclspec-function-declaration:
 *         attribute-specifier-seq_opt declarator ;
 *
 *     function-definition:
 *         attribute-specifier-seq_opt decl-specifier-seq_opt declarator virt-specifier-seq_opt function-body
 *         attribute-specifier-seq_opt decl-specifier-seq_opt declarator requires-clause function-body
 *
 * The third alternative is [dcl.struct.bind]'s structured binding
 * declaration (C++17); virt-specifier-seq is a member's
 * (member-declaration.cpp), requires-clause P7's.  A declaration
 * whose first declarator declares a function and is followed by a
 * function-body is a function-definition; a decl-specifier-seq_opt that is
 * empty is a constructor's, destructor's or conversion function's
 * ([class.ctor], [class.dtor]: S::S() { }).
 */
NodeIndex Parser::block_or_function_declaration()
{
    size_t mark = begin_node();
    TokenIndex first = position;
    /* [ext:gnu_attributes] a GNU attribute or __declspec before the
       declaration is a decl-specifier as clang takes it, with no
       attribute-specifier-seq's rule of an init-declarator-list */
    bool gnu_first = at_gnu_attribute();
    NodeIndex attributes = attribute_specifier_seq();
    if (failed())
        return 0;
    if (gnu_first)
        attributes = 0;
    DeclSpecifierFacts specifiers;
    /* [temp.res]/5: "a decl-specifier of the decl-specifier-seq of a
       simple-declaration or a function-definition in namespace scope" */
    specifiers.implicit_typename =
        !block_scope &&
        tokens.files.behavior.has(LanguageFeature::ImplicitTypename);
    decl_specifier_seq(specifiers, false);
    if (failed())
        return 0;
    return simple_declaration_rest(mark, first, specifiers, attributes != 0);
}

NodeIndex Parser::simple_declaration_rest(size_t mark, TokenIndex first,
                                          const DeclSpecifierFacts &specifiers,
                                          bool attributes)
{
    /* [class.friend]/1: "A friend of a class is a function or class that
       is given permission to name the private and protected members of
       the class": the friend specifier ([dcl.friend]/1) is for a
       member-declaration (member-declaration.cpp), not this declaration */
    if (specifiers.friend_)
        return violates("friend only in a member-declaration", "dcl.friend",
                        specifiers.friend_at);
    if (at(PreprocessingOpOrPunc::Semicolon)) {
        /* decl-specifier-seq init-declarator-list_opt ; ([dcl.pre]/5:
           "the decl-specifier-seq shall introduce one or more names into
           the program": a semantic rule) */
        if (!specifiers.node)
            return expected("a declaration", "dcl.pre");
        /* attribute-specifier-seq decl-specifier-seq init-declarator-list ; */
        if (attributes)
            return expected("an init-declarator-list after an "
                            "attribute-specifier-seq and decl-specifier-seq",
                            "dcl.pre");
        /* [dcl.type.elab]/1: "If an elaborated-type-specifier is the sole
           constituent of a declaration, the declaration is ill-formed
           unless it is an explicit specialization, an explicit
           instantiation or it has one of the following forms: class-key
           attribute-specifier-seq_opt identifier ; ..." (the others are
           friend declarations, P5's) */
        /* [temp.explicit]/1: "A class, function, variable, or member
           template specialization can be explicitly instantiated": no
           enumeration */
        if (explicit_instantiation_ && specifiers.elaborated &&
            keyword_of(tokens[specifiers.elaborated_at]) ==
                StandardKeyword::Enum)
            return violates("no enumeration in an explicit-instantiation",
                            "temp.explicit", specifiers.elaborated_at);
        if (specifiers.elaborated && specifiers.count == 1 &&
            !specifiers.elaborated_declaring_form && !explicit_declaration)
            return violates("an elaborated-type-specifier alone only as "
                            "class-key attribute-specifier-seq_opt "
                            "identifier ;",
                            "dcl.type.elab", specifiers.elaborated_at);
        add_token();
        return finish_node(SyntaxKind::SimpleDeclaration, mark, first);
    }
    if (structured_binding_follows() ||
        (tokens.files.behavior.sema2 && specifiers.node &&
         structured_binding_after_pointers())) {
        /* attribute-specifier-seq_opt decl-specifier-seq ref-qualifier_opt
           [ identifier-list ] initializer ; */
        if (!specifiers.node) {
            /* Microsoft's ATL attributes, [uuid("...")] before a
               declaration: an extension, P9's */
            const ImplementationDefinedBehavior &b = tokens.files.behavior;
            if (b.microsoft_extensions || b.microsoft_compatibility)
                return beyond_this_step();
            return expected("a decl-specifier-seq", "dcl.struct.bind");
        }
        structured_binding_identifiers();
        if (failed())
            return 0;
        if (!initializer() && !failed())
            return expected("an initializer", "dcl.struct.bind");
        if (failed())
            return 0;
        if (!accept(PreprocessingOpOrPunc::Semicolon))
            return expected("';' after the declaration", "dcl.pre");
        return finish_node(SyntaxKind::SimpleDeclaration, mark, first,
                           SyntaxFact::StructuredBinding);
    }

    DeclaratorFacts facts;
    facts.typeless = !specifiers.has_defining_type_specifier;
    size_t list_mark = begin_node();
    TokenIndex list_first = position;
    if (template_declarator_violates(specifiers, true))
        return 0;
    declarator(DeclaratorForm::Concrete, facts);
    if (failed())
        return 0;
    /* [basic.scope.pdecl]/1: "The point of declaration for a name is
       immediately after its complete declarator and before its initializer
       (if any)" */
    if (facts.name && !facts.qualified_id)
        declare_declarator(specifiers, facts);
    bool function = facts.first == Derivation::Function;
    if (function && specifiers.auto_type)
        return auto_type_misplaced(specifiers.auto_type);
    bool placeholder_parameter = facts.placeholder_parameter;
    /* [dcl.decl]/1: init-declarator: declarator requires-clause, and
       [dcl.fct.def.general]/1: declarator requires-clause function-body */
    /* [dcl.decl]/3 [impl.clang] as clang reads it: "trailing requires clause
       can only be used when declaring a function" */
    if (at(StandardKeyword::Requires) && !function &&
        facts.first != Derivation::None &&
        !misplaced_requires_clause(
            "trailing requires clause can only be used when declaring a "
            "function"))
        return 0;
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
    }
    /* function-body: ctor-initializer_opt compound-statement (a
       constructor's ctor-initializer, [class.base.init]),
       function-try-block, = default ;, = delete ; */
    if (function &&
        (at(PreprocessingOpOrPunc::LeftBrace) ||
         at(PreprocessingOpOrPunc::Colon) || at(StandardKeyword::Try) ||
         (at(PreprocessingOpOrPunc::Equal) &&
          (at(StandardKeyword::Default, 1) ||
           at(StandardKeyword::Delete, 1))))) {
        /* [dcl.typedef]/1: "nor in the decl-specifier-seq of a
           function-definition" */
        if (specifiers.typedef_)
            return violates("no typedef in a function-definition",
                            "dcl.typedef", specifiers.typedef_at);
        /* [dcl.fct.def.general]/2: "A function shall be defined only in
           namespace or class scope." */
        if (block_scope)
            return violates("a function-definition only in namespace or "
                            "class scope",
                            "dcl.fct.def.general", position);
        function_body(facts);
        if (failed())
            return 0;
        return finish_node(SyntaxKind::FunctionDefinition, mark, first,
                           SyntaxFacts().with(SyntaxFact::PlaceholderParameter,
                                              placeholder_parameter));
    }
    if (!specifiers.node && !facts.qualified_id) {
        /* nodeclspec-function-declaration is a member's, or an
           explicit-specialization's: a declaration at namespace scope
           needs a decl-specifier-seq, whatever grammar a later step reads
           in its declarator (f<int>(); of a function template f, clang's
           "a type specifier is required for all declarations") */
        if (!block_scope &&
            names.kind_of(names.current()) == ScopeKind::Namespace)
            return violates_whatever_the_names(
                "a decl-specifier-seq in a declaration at namespace scope",
                "dcl.spec", first);
        return expected("a decl-specifier-seq", "dcl.spec");
    }

    /* init-declarator-list:
           init-declarator
           init-declarator-list , init-declarator
       the first init-declarator's declarator is parsed already */
    init_declarator(specifiers, facts, true);
    if (failed())
        return 0;
    unsigned count = 1;
    while (accept(PreprocessingOpOrPunc::Comma)) {
        if (template_declarator_violates(specifiers, false))
            return 0;
        DeclaratorFacts next;
        init_declarator(specifiers, next, false);
        if (failed())
            return 0;
        placeholder_parameter =
            placeholder_parameter || next.placeholder_parameter;
        count++;
    }
    if (count > 1)
        finish_node(SyntaxKind::InitDeclaratorList, list_mark, list_first);
    if (!accept(PreprocessingOpOrPunc::Semicolon))
        return expected("';' after the declaration", "dcl.pre");
    return finish_node(SyntaxKind::SimpleDeclaration, mark, first,
                       SyntaxFacts().with(SyntaxFact::PlaceholderParameter,
                                          placeholder_parameter));
}

/*
 *     static_assert-declaration:
 *       static_assert ( constant-expression ) ;
 *       static_assert ( constant-expression , string-literal ) ;
 */
bool Parser::shared_declaration_alternative(NodeIndex *n)
{
    if (at(StandardKeyword::Using) && at(StandardKeyword::Enum, 1))
        *n = using_enum_declaration();
    else if (at(StandardKeyword::Using) && at_identifier(1) &&
             (at(PreprocessingOpOrPunc::Equal, 2) || at_attribute_specifier(2)))
        *n = alias_declaration();
    else if (at(StandardKeyword::Using))
        *n = using_declaration();
    else if (at(StandardKeyword::StaticAssert))
        *n = static_assert_declaration();
    else if (at(StandardKeyword::Enum) && opaque_enum_declaration_follows())
        *n = opaque_enum_declaration();
    else
        return false;
    return true;
}

NodeIndex Parser::static_assert_declaration()
{
    size_t mark = begin_node();
    TokenIndex first = position;
    add_token();
    if (!accept(PreprocessingOpOrPunc::LeftParenthesis))
        return expected("'(' after static_assert", "dcl.pre");
    constant_expression();
    if (failed())
        return 0;
    if (accept(PreprocessingOpOrPunc::Comma)) {
        if (peek().literal != LiteralKind::StringLiteral)
            return expected("a string-literal", "dcl.pre");
        add_token();
    }
    if (!accept(PreprocessingOpOrPunc::RightParenthesis))
        return expected("')'", "dcl.pre");
    if (!accept(PreprocessingOpOrPunc::Semicolon))
        return expected("';' after the static_assert-declaration", "dcl.pre");
    return finish_node(SyntaxKind::StaticAssertDeclaration, mark, first);
}

/*
 *     alias-declaration:
 *         using identifier attribute-specifier-seq_opt = defining-type-id ;
 *
 * [dcl.typedef]/2: "the identifier following the using keyword becomes a
 * typedef-name".  [basic.scope.pdecl]/3: its point of declaration is
 * immediately after the defining-type-id.
 */
NodeIndex Parser::alias_declaration()
{
    size_t mark = begin_node();
    TokenIndex first = position;
    add_token();
    uint32_t name = tokens.identifier(position);
    add_token();
    attribute_specifier_seq();
    if (failed())
        return 0;
    if (!accept(PreprocessingOpOrPunc::Equal))
        return expected("'=' in the alias-declaration", "dcl.pre");
    size_t type_mark = begin_node();
    TokenIndex type_first = position;
    DeclSpecifierFacts specifiers;
    specifiers.alias_type_id = true;
    /* [temp.res]/5: the defining-type-id of an alias-declaration */
    specifiers.implicit_typename =
        tokens.files.behavior.has(LanguageFeature::ImplicitTypename);
    decl_specifier_seq(specifiers, true);
    if (failed())
        return 0;
    if (!specifiers.node)
        return expected("a defining-type-specifier-seq", "dcl.name");
    DeclaratorFacts facts;
    declarator(DeclaratorForm::Abstract, facts);
    if (failed())
        return 0;
    finish_node(SyntaxKind::DefiningTypeId, type_mark, type_first);
    if (!accept(PreprocessingOpOrPunc::Semicolon))
        return expected("';' after the alias-declaration", "dcl.pre");
    /* [dcl.typedef]/2: the typedef-name is a synonym of the type: of a
       class's, its members are found through it ([basic.lookup.qual]) */
    ScopeIndex region = 0;
    if (facts.first == Derivation::None)
        region = specifiers.type_region;
    /* [temp.alias]/2: an alias template's specializations are dependent by
       their arguments, not by its name: EL<int> in template<class T> using
       EL = E<T> is no dependent type; where the parser knows the class the
       alias names (its region), else its members stay opaque as dependent
       ones.  Outside every template nothing is dependent (V8's
       AB = UnionOf<A, B>, an alias template the parser cannot follow:
       AB::Without<B> names a template) */
    NameKind alias_kind = declared_kind(NameKind::TypeName);
    names.declare(name, alias_kind, region,
                  specifiers.dependent &&
                      !(alias_kind == NameKind::TemplateName && region) &&
                      names.in_template());
    return finish_node(SyntaxKind::AliasDeclaration, mark, first);
}

/* attribute-declaration: [dcl.pre]/3 "Except where otherwise specified,
   the meaning of an attribute-declaration is implementation-defined." */
NodeIndex Parser::attribute_declaration()
{
    size_t mark = begin_node();
    TokenIndex first = position;
    attribute_specifier_seq();
    if (failed())
        return 0;
    if (!accept(PreprocessingOpOrPunc::Semicolon))
        return expected("';' after the attribute-specifier-seq", "dcl.pre");
    return finish_node(SyntaxKind::AttributeDeclaration, mark, first);
}

} // namespace cplusplus
