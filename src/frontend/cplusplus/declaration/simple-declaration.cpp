/*
 * simple-declaration.cpp: [dcl.pre] Declarations: preamble.
 *
 *     declaration-seq:
 *         declaration
 *         declaration-seq declaration
 */
#include "../cplusplus-internal.h"
#include "frontend/cplusplus/sema.h"

namespace cplusplus
{

/* declaration-seq, or nothing when there is no declaration (the callers
   have declaration-seq_opt); inside braces it ends at the '}' */
node_index parser::declaration_seq(bool until_closing_brace)
{
    size_t mark = begin_node();
    token_index first = position;
    while (!at_end()) {
        if (until_closing_brace && at(preprocessing_op_or_punc::RIGHT_BRACE))
            break;
        declaration();
    }
    if (position == first)
        return 0;
    return finish_node(syntax_kind::declaration_seq, mark, first);
}

namespace
{

/*
 * Whether tokens [first, end) use grammar a later step of
 * doc/PLAN-cxx-parse.md writes: then a declaration that did not parse is
 * kept as an unparsed node, not reported.  These are templates, modules
 * and the extensions' keywords (P7-P9).
 */
bool uses_later_grammar(parser &p, token_index first, token_index end,
                        bool statement)
{
    for (token_index i = first; i < end; i++) {
        const token &t = p.tokens[i];
        switch (p.keyword_of(t)) {
        case standard_keyword::asm_:
        case standard_keyword::extension:
            return true;
        default:
            break;
        }
        /* in a statement a '<' after a name that may be a template's sets
           unknown_name */
        if (!statement && is_operator(t, preprocessing_op_or_punc::LESS))
            return true;
        if (t.kind == token_kind::identifier) {
            /* the reserved identifiers ([lex.name]/3) the implementations
               use for their extensions: __attribute__, __builtin_va_list */
            owned_buffer spelling;
            p.tokens.spelling(i, spelling.get());
            const char *s = spelling.data();
            if (spelling.size() >= 2 && s[0] == '_' &&
                (s[1] == '_' || (s[1] >= 'A' && s[1] <= 'Z')))
                return true;
        }
    }
    return false;
}

} // namespace

VPRIV bool statement_uses_later_grammar(parser &p, token_index first,
                                        token_index end)
{
    return uses_later_grammar(p, first, end, true);
}

/* [lex.name]/2 Table 4: module, import and export are identifiers with
   special meaning at the start of a declaration; where [cpp.module] and
   [cpp.import] made them the module-keyword, import-keyword and
   export-keyword, phase 7 gives them no token kind of [lex.token] */
bool parser::starts_module_declaration()
{
    owned_buffer spelling;
    tokens.spelling(position, spelling.get());
    size_t n = spelling.size();
    const char *s = spelling.data();
    return (n == 6 && !memcmp(s, "module", 6)) ||
           (n == 6 && !memcmp(s, "import", 6)) ||
           (n == 6 && !memcmp(s, "export", 6));
}

/* -fcxx-debug-fallbacks: why the tokens from first stay as they are (a
   declaration or a statement), by the failure that stopped their parse */
void parser::report_fallback(token_index first,
                             const failure_state &failed_with)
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
    owned_buffer spelling;
    tokens.spelling(failed_with.at, spelling.get());
    source_position at = tokens.position(failed_with.at);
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
node_index parser::declaration()
{
    return recover_declaration(&parser::declaration_alternative);
}

node_index parser::recover_declaration(node_index (parser::*alternative)())
{
    token_index first = position;
    failure_state failed_with;
    /* the statements of a function-body recover here or in a statement,
       the member-declarations of a class here: what the enclosing
       declaration noted is restored when this one is done */
    struct recovery_point {
        parser &p;
        unsigned level;
        bool block_scope, unknown_name, limit;
        explicit recovery_point(parser &p)
            : p(p), level(p.recovery_level), block_scope(p.block_scope),
              unknown_name(p.unknown_name), limit(p.nesting_limit_exceeded)
        {
            p.block_scope = false;
            p.unknown_name = false;
            p.nesting_limit_exceeded = false;
            p.declaration_speculations = 0;
            p.speculation_limit_exceeded = false;
        }
        ~recovery_point()
        {
            p.recovery_level = level;
            p.block_scope = block_scope;
            p.unknown_name = unknown_name;
            p.nesting_limit_exceeded = limit;
        }
    } recovery(*this);
    {
        tentative_parse attempt(*this);
        recovery_level = speculation;
        node_index n = (this->*alternative)();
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
        failed_with = failure_state();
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
        failed_with.id = diagnostic_id::parse_violation;
        unknown_name = false;
        nesting_limit_exceeded = false;
    }
    /* the tokens were not a declaration of the grammar written so far */
    report_fallback(first, failed_with);
    size_t messages = diagnostics.messages.size();
    node_index n = unparsed_declaration();
    /* a declaration that named something the parser does not know may have
       failed for what the name is (a type, a template): a later step's */
    if (!limit && !failed_with.whatever_the_names &&
        (failed_with.beyond_step || unknown_name ||
         uses_later_grammar(*this, first, position, false))) {
        /* whatever grammar its tokens are, a declaration ends with ';' or
           with the '}' of its own braces: one that runs into the '}' of
           the region it is in is erroneous in every step (the splitter
           said so) */
        bool runs_into_brace =
            position > first && at(preprocessing_op_or_punc::RIGHT_BRACE) &&
            !is_operator(tokens[position - 1],
                         preprocessing_op_or_punc::SEMICOLON) &&
            !is_operator(tokens[position - 1],
                         preprocessing_op_or_punc::RIGHT_BRACE);
        if (tree[n].kind == syntax_kind::erroneous && runs_into_brace)
            return n;
        counters.beyond_step++;
        if (tree[n].kind == syntax_kind::erroneous) {
            /* the splitter's bracket diagnostics are about tokens a later
               step reads: not reported yet, and the node is unparsed */
            if (diagnostics.messages.size() > messages) {
                diagnostics.messages.resize(messages);
                diagnostics.error_count--;
            }
            pending.resize(pending.size() - 1);
            tree.truncate(n.index());
            n = tree.make(syntax_kind::unparsed, {}, first, position);
            add(n);
        }
        if (tree[n].kind == syntax_kind::unparsed) {
            unparsed_reason why;
            why.first = first;
            why.at = failed_with.at;
            why.expected = failed_with.expected;
            why.subclause = failed_with.subclause;
            why.later_step = failed_with.beyond_step;
            unparsed_reasons.append(why);
        }
        return n;
    }
    if (tree[n].kind == syntax_kind::unparsed) {
        /* the declaration is erroneous: the splitter found its end, the
           failed parse where it went wrong */
        pending.resize(pending.size() - 1);
        tree.truncate(n.index());
        n = tree.make(syntax_kind::erroneous, {}, first, position);
        add(n);
        diagnostics.issue(failed_with.id, tokens.location(failed_with.at))
            << failed_with.expected << failed_with.subclause;
    }
    return n;
}

/* which alternative of declaration the tokens are, by their first ones */
node_index parser::declaration_alternative()
{
    if (at(extension_keyword::extension)) /* [ext.gnu] */
        return gnu_extension_prefixed(&parser::declaration_alternative);
    size_t mark = begin_node();
    node_index n = 0;
    token_index first = position;
    unsigned after_attributes = attribute_specifier_seq_end(0);
    if (after_attributes) {
        if (at(preprocessing_op_or_punc::SEMICOLON, after_attributes))
            n = attribute_declaration();
        else if (at(standard_keyword::using_, after_attributes) &&
                 at(standard_keyword::namespace_, after_attributes + 1))
            n = using_directive();
        else if (at(standard_keyword::asm_, after_attributes))
            n = asm_declaration();
        else if (at(standard_keyword::extern_, after_attributes) &&
                 peek(after_attributes + 1).literal ==
                     literal_kind::string_literal)
            n = linkage_specification();
        else if (at(standard_keyword::using_, after_attributes))
            /* before a using-declaration or alias-declaration: clang's
               extension, P9's */
            return beyond_this_step();
        else if (deduction_guide_follows())
            n = deduction_guide();
        else
            n = block_or_function_declaration();
    } else if (at(preprocessing_op_or_punc::SEMICOLON)) {
        add_token();
        n = finish_node(syntax_kind::empty_declaration, mark, first);
    } else if (at(standard_keyword::namespace_) ||
               (at(standard_keyword::inline_) &&
                at(standard_keyword::namespace_, 1))) {
        if (at_identifier(1) && at(preprocessing_op_or_punc::EQUAL, 2))
            n = namespace_alias_definition();
        else
            n = namespace_definition();
    } else if (at(standard_keyword::using_) &&
               at(standard_keyword::namespace_, 1)) {
        n = using_directive();
    } else if (shared_declaration_alternative(&n)) {
    } else if (at(standard_keyword::asm_)) {
        n = asm_declaration();
    } else if (at(standard_keyword::extern_) &&
               peek(1).literal == literal_kind::string_literal) {
        n = linkage_specification();
    } else if (at_phase4_keyword(preprocessing_token_kind::import_keyword)) {
        n = module_import_declaration();
    } else if (at_phase4_keyword(preprocessing_token_kind::export_keyword) &&
               !at_module_declaration()) {
        n = export_declaration();
    } else if (at_phase4_keyword(preprocessing_token_kind::module_keyword) ||
               at_phase4_keyword(preprocessing_token_kind::export_keyword)) {
        /* [basic.link]/2: a module-declaration, a global or private module
           fragment only where translation-unit puts them */
        n = expected("a declaration (a module-declaration only at the start "
                     "of the translation unit)",
                     "basic.link");
    } else if (at(standard_keyword::template_) ||
               (at(standard_keyword::extern_) &&
                at(standard_keyword::template_, 1))) {
        n = template_declaration(&parser::declaration_alternative);
    } else if (deduction_guide_follows()) {
        n = deduction_guide();
    } else if (at(standard_keyword::export_)) {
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
node_index parser::block_or_function_declaration()
{
    size_t mark = begin_node();
    token_index first = position;
    /* [ext:gnu_attributes] a GNU attribute or __declspec before the
       declaration is a decl-specifier as clang takes it, with no
       attribute-specifier-seq's rule of an init-declarator-list */
    bool gnu_first = at_gnu_attribute();
    node_index attributes = attribute_specifier_seq();
    if (failed())
        return 0;
    if (gnu_first)
        attributes = 0;
    decl_specifier_facts specifiers;
    /* [temp.res]/5: "a decl-specifier of the decl-specifier-seq of a
       simple-declaration or a function-definition in namespace scope" */
    specifiers.implicit_typename =
        !block_scope &&
        tokens.files.behavior.has(language_feature::implicit_typename);
    decl_specifier_seq(specifiers, false);
    if (failed())
        return 0;
    return simple_declaration_rest(mark, first, specifiers, attributes != 0);
}

node_index
parser::simple_declaration_rest(size_t mark, token_index first,
                                const decl_specifier_facts &specifiers,
                                bool attributes)
{
    /* [class.friend]/1: "A friend of a class is a function or class that
       is given permission to name the private and protected members of
       the class": the friend specifier ([dcl.friend]/1) is for a
       member-declaration (member-declaration.cpp), not this declaration */
    if (specifiers.friend_)
        return violates("friend only in a member-declaration", "dcl.friend",
                        specifiers.friend_at);
    if (at(preprocessing_op_or_punc::SEMICOLON)) {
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
                standard_keyword::enum_)
            return violates("no enumeration in an explicit-instantiation",
                            "temp.explicit", specifiers.elaborated_at);
        if (specifiers.elaborated && specifiers.count == 1 &&
            !specifiers.elaborated_declaring_form && !explicit_declaration)
            return violates("an elaborated-type-specifier alone only as "
                            "class-key attribute-specifier-seq_opt "
                            "identifier ;",
                            "dcl.type.elab", specifiers.elaborated_at);
        add_token();
        return finish_node(syntax_kind::simple_declaration, mark, first);
    }
    if (structured_binding_follows()) {
        /* attribute-specifier-seq_opt decl-specifier-seq ref-qualifier_opt
           [ identifier-list ] initializer ; */
        if (!specifiers.node) {
            /* Microsoft's ATL attributes, [uuid("...")] before a
               declaration: an extension, P9's */
            const implementation_defined_behavior &b = tokens.files.behavior;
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
        if (!accept(preprocessing_op_or_punc::SEMICOLON))
            return expected("';' after the declaration", "dcl.pre");
        return finish_node(syntax_kind::simple_declaration, mark, first);
    }

    declarator_facts facts;
    size_t list_mark = begin_node();
    token_index list_first = position;
    if (template_declarator_violates(specifiers, true))
        return 0;
    declarator(declarator_form::concrete, facts);
    if (failed())
        return 0;
    /* [basic.scope.pdecl]/1: "The point of declaration for a name is
       immediately after its complete declarator and before its initializer
       (if any)" */
    if (facts.name && !facts.qualified_id)
        declare_declarator(specifiers, facts);
    bool function = facts.first == derivation::function;
    /* [dcl.decl]/1: init-declarator: declarator requires-clause, and
       [dcl.fct.def.general]/1: declarator requires-clause function-body */
    /* [dcl.decl]/3 [impl.clang] as clang reads it: "trailing requires clause
       can only be used when declaring a function" */
    if (at(standard_keyword::requires_) && !function)
        return violates("a requires-clause only after a function's declarator",
                        "dcl.decl", position);
    if (at(standard_keyword::requires_)) {
        requires_clause();
        if (failed())
            return 0;
    }
    /* function-body: ctor-initializer_opt compound-statement (a
       constructor's ctor-initializer, [class.base.init]),
       function-try-block, = default ;, = delete ; */
    if (function &&
        (at(preprocessing_op_or_punc::LEFT_BRACE) ||
         at(preprocessing_op_or_punc::COLON) || at(standard_keyword::try_) ||
         (at(preprocessing_op_or_punc::EQUAL) &&
          (at(standard_keyword::default_, 1) ||
           at(standard_keyword::delete_, 1))))) {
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
        return finish_node(syntax_kind::function_definition, mark, first);
    }
    if (!specifiers.node && !facts.qualified_id) {
        /* nodeclspec-function-declaration is a member's, or an
           explicit-specialization's: a declaration at namespace scope
           needs a decl-specifier-seq, whatever grammar a later step reads
           in its declarator (f<int>(); of a function template f, clang's
           "a type specifier is required for all declarations") */
        if (!block_scope &&
            names.kind_of(names.current()) == scope_kind::namespace_)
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
    while (accept(preprocessing_op_or_punc::COMMA)) {
        if (template_declarator_violates(specifiers, false))
            return 0;
        declarator_facts next;
        init_declarator(specifiers, next, false);
        if (failed())
            return 0;
        count++;
    }
    if (count > 1)
        finish_node(syntax_kind::init_declarator_list, list_mark, list_first);
    if (!accept(preprocessing_op_or_punc::SEMICOLON))
        return expected("';' after the declaration", "dcl.pre");
    return finish_node(syntax_kind::simple_declaration, mark, first);
}

/*
 *     static_assert-declaration:
 *       static_assert ( constant-expression ) ;
 *       static_assert ( constant-expression , string-literal ) ;
 */
bool parser::shared_declaration_alternative(node_index *n)
{
    if (at(standard_keyword::using_) && at(standard_keyword::enum_, 1))
        *n = using_enum_declaration();
    else if (at(standard_keyword::using_) && at_identifier(1) &&
             (at(preprocessing_op_or_punc::EQUAL, 2) ||
              at_attribute_specifier(2)))
        *n = alias_declaration();
    else if (at(standard_keyword::using_))
        *n = using_declaration();
    else if (at(standard_keyword::static_assert_))
        *n = static_assert_declaration();
    else if (at(standard_keyword::enum_) && opaque_enum_declaration_follows())
        *n = opaque_enum_declaration();
    else
        return false;
    return true;
}

node_index parser::static_assert_declaration()
{
    size_t mark = begin_node();
    token_index first = position;
    add_token();
    if (!accept(preprocessing_op_or_punc::LEFT_PARENTHESIS))
        return expected("'(' after static_assert", "dcl.pre");
    constant_expression();
    if (failed())
        return 0;
    if (accept(preprocessing_op_or_punc::COMMA)) {
        if (peek().literal != literal_kind::string_literal)
            return expected("a string-literal", "dcl.pre");
        add_token();
    }
    if (!accept(preprocessing_op_or_punc::RIGHT_PARENTHESIS))
        return expected("')'", "dcl.pre");
    if (!accept(preprocessing_op_or_punc::SEMICOLON))
        return expected("';' after the static_assert-declaration", "dcl.pre");
    return finish_node(syntax_kind::static_assert_declaration, mark, first);
}

/*
 *     alias-declaration:
 *         using identifier attribute-specifier-seq_opt = defining-type-id ;
 *
 * [dcl.typedef]/2: "the identifier following the using keyword becomes a
 * typedef-name".  [basic.scope.pdecl]/3: its point of declaration is
 * immediately after the defining-type-id.
 */
node_index parser::alias_declaration()
{
    size_t mark = begin_node();
    token_index first = position;
    add_token();
    uint32_t name = tokens.identifier(position);
    add_token();
    attribute_specifier_seq();
    if (failed())
        return 0;
    if (!accept(preprocessing_op_or_punc::EQUAL))
        return expected("'=' in the alias-declaration", "dcl.pre");
    size_t type_mark = begin_node();
    token_index type_first = position;
    decl_specifier_facts specifiers;
    specifiers.alias_type_id = true;
    /* [temp.res]/5: the defining-type-id of an alias-declaration */
    specifiers.implicit_typename =
        tokens.files.behavior.has(language_feature::implicit_typename);
    decl_specifier_seq(specifiers, true);
    if (failed())
        return 0;
    if (!specifiers.node)
        return expected("a defining-type-specifier-seq", "dcl.name");
    declarator_facts facts;
    declarator(declarator_form::abstract, facts);
    if (failed())
        return 0;
    finish_node(syntax_kind::defining_type_id, type_mark, type_first);
    if (!accept(preprocessing_op_or_punc::SEMICOLON))
        return expected("';' after the alias-declaration", "dcl.pre");
    /* [dcl.typedef]/2: the typedef-name is a synonym of the type: of a
       class's, its members are found through it ([basic.lookup.qual]) */
    scope_index region = 0;
    if (facts.first == derivation::none)
        region = specifiers.type_region;
    /* [temp.alias]/2: an alias template's specializations are dependent by
       their arguments, not by its name: EL<int> in template<class T> using
       EL = E<T> is no dependent type; where the parser knows the class the
       alias names (its region), else its members stay opaque as dependent
       ones.  Outside every template nothing is dependent (V8's
       AB = UnionOf<A, B>, an alias template the parser cannot follow:
       AB::Without<B> names a template) */
    name_kind alias_kind = declared_kind(name_kind::type_name);
    names.declare(name, alias_kind, region,
                  specifiers.dependent &&
                      !(alias_kind == name_kind::template_name && region) &&
                      names.in_template());
    return finish_node(syntax_kind::alias_declaration, mark, first);
}

} // namespace cplusplus

namespace cplusplus
{

/* attribute-declaration: [dcl.pre]/3 "Except where otherwise specified,
   the meaning of an attribute-declaration is implementation-defined." */
node_index parser::attribute_declaration()
{
    size_t mark = begin_node();
    token_index first = position;
    attribute_specifier_seq();
    if (failed())
        return 0;
    if (!accept(preprocessing_op_or_punc::SEMICOLON))
        return expected("';' after the attribute-specifier-seq", "dcl.pre");
    return finish_node(syntax_kind::attribute_declaration, mark, first);
}

/*
 *     empty-declaration:
 *         ';'
 *
 * [dcl.pre]/7: "An empty-declaration has no effect."
 */
/* [class.static.data]/3 (C++11, C++14): a constexpr static data member is
   initialized in its class and "the namespace scope definition shall not
   contain an initializer"; from C++17 the member is inline
   ([dcl.constexpr]/1) and that declaration a redundant redeclaration
   ([depr.static.constexpr]/1): A::x names a constexpr static data member
   of class A */
bool semantic_analysis::constexpr_member_redeclaration(
    const declarator_meaning &m) const
{
    if (!m.qualifier || !is_class_entity(m.qualifier))
        return false;
    entity_index e = entity_table.find(m.qualifier, tokens.identifier(m.id));
    return e && entity_table[e].kind == entity_kind::variable &&
           entity_table[e].constexpr_;
}

/* [dcl.constexpr]/10 "shall be initialized", which the member's in-class
   initializer ([class.static.data]/4: a const one of literal type) has
   done: [ext.clang] clang accepts constexpr on the definition of a
   static const member (V8's SwissNameDictionary::kGroupWidth) */
bool semantic_analysis::member_initialized_in_class(
    const declarator_meaning &m) const
{
    if (!m.qualifier || !is_class_entity(m.qualifier))
        return false;
    entity_index e = entity_table.find(m.qualifier, tokens.identifier(m.id));
    if (!e || entity_table[e].kind != entity_kind::variable ||
        entity_table[e].nonstatic_member)
        return false;
    return entity_table[e].initializer_declared &&
           entity_table[e].type.cv().has(cv_const);
}

analysis_result semantic_analysis::empty_declaration(EmptyDeclaration)
{
    return analysis_result::well_formed;
}

/*
 * [dcl.pre]/6: "In a static_assert-declaration, the constant-expression
 * shall be a contextually converted constant expression of type bool.  If
 * the value of the expression when so converted is true, the declaration
 * has no effect.  Otherwise, the program is ill-formed".
 *
 * An expression that is not a constant expression is left unsupported:
 * analysis takes some expressions for ones that are not (an invocation of
 * a constexpr function, until the evaluator has its rules).
 */
analysis_result
semantic_analysis::static_assert_declaration(StaticAssertDeclaration n)
{
    /* static_assert ( constant-expression [, string-literal] ) ; */
    if (n.size() < 5)
        return not_supported_because(n, "dcl.pre",
                                     "a static_assert of unexpected shape");
    bool constant = false, value = false;
    unsigned temporaries_before = constant_only_temporaries;
    constant_only++;
    analysis_result r = bool_constant_expression(n, n[2], constant, value);
    constant_only--;
    if (r != analysis_result::well_formed)
        return r;
    /* (a member of a temporary let through for the evaluator, which may
       be wrong about it: only a true assertion is believed) */
    if (constant_only_temporaries != temporaries_before &&
        (!constant || !value))
        return not_supported_because(
            n, "class.temporary",
            "a static_assert on a temporary's member that does not hold");
    if (!constant && constant_stop == 3 && evaluation_rule_note()) {
        char text[256];
        snprintf(text, sizeof text,
                 "the expression is not a constant expression: %s",
                 evaluation_rule_note());
        return ill_formed(n, text, "expr.const");
    }
    if (!constant && constant_stop == 3)
        return ill_formed(n,
                          "the expression is not a constant expression: the "
                          "evaluation applies a rule of [expr.const]/5",
                          "expr.const");
    if (!constant) {
        analysis_result refused = not_supported(n, expr_const_reason());
        evaluator_stop_detail();
        return refused;
    }
    if (!value) {
        /* [dcl.pre]: "the resulting diagnostic message should include the
           text of the static_assert-message"; the expression is where
           [impl.clang] reports it */
        owned_buffer message;
        if (n.size() > 5 && n[4].is_token())
            tokens.spelling(n[4].token(), message.get());
        const char *words = message.data();
        size_t length = message.size();
        if (length > 1 && !words[length - 1])
            length--;
        if (length >= 2 && words[0] == '"' && words[length - 1] == '"') {
            words++;
            length -= 2;
        }
        char text[512];
        if (length)
            snprintf(text, sizeof text, "static assertion failed: %.*s",
                     static_cast<int>(length), words);
        else
            snprintf(text, sizeof text, "static assertion failed");
        return ill_formed(n[2], text, "dcl.pre");
    }
    return analysis_result::well_formed;
}

/*
 * [dcl.typedef]/2: "A typedef-name can also be introduced by an
 * alias-declaration.  The identifier following the using keyword becomes a
 * typedef-name and the optional attribute-specifier-seq following the
 * identifier appertains to that typedef-name."  Its defining-type-id
 * neither defines nor declares a class or enumeration here, and the
 * alias-declaration has no attributes.
 */
Analysed<semantic_analysis::TypedefMeaning>
semantic_analysis::alias_type(AliasDeclaration n, bool may_define)
{
    TypedefMeaning alias;
    alias.name = n.identifier().token();
    qualified_type &type = alias.type;
    /* using identifier attribute-specifier-seq_opt = defining-type-id ;
       the attributes only those that change nothing vcc generates and
       [ext:gnu_attributes] aligned, mode, vector_size and clang's
       ext_vector_type */
    uint32_t type_at = 3;
    gnu_attributes g;
    if (n.size() == 6 && (attributes_without_effect(n[2]) ||
                          gnu_attributes_without_effect(n[2]))) {
        /* (GNU's too: libc++'s _LIBCPP_DEPRECATED_IN_CXX17, a diagnostic) */
        type_at = 4;
    } else if (n.size() == 6 && !n[2].is_token()) {
        g.ext_vector.allowed =
            tokens.files.behavior.has(extension::clang_ext_vector_type);
        if (n[2].is(syntax_kind::attribute_specifier_seq)) {
            for (SyntaxElement each : n[2].elements()) {
                VTRY(r, gnu_attribute_specifier(each, g));
            }
        } else {
            VTRY(r, gnu_attribute_specifier(n[2], g));
        }
        if (g.flags.without(GnuFlag::mode | GnuFlag::vector_size) ||
            g.section || g.abi_tag)
            return not_supported_because(
                n, "dcl.attr",
                "a __declspec or attribute before a using alias");
        type_at = 4;
    }
    if (n.size() != type_at + 2 ||
        !n[type_at].is(syntax_kind::defining_type_id))
        return not_supported_because(
            n, "dcl.attr", "an alias-declaration of unexpected shape");
    auto id = n[type_at];
    if (!id.size() || id.size() > 2 || id[0].is_token())
        return not_supported_because(
            n, "dcl.typedef", "an alias with no defining-type-id specifiers");
    /* (a simple-template-id counts as declares_class too: the
       class-specifiers are looked for; an elaborated-type-specifier names
       the class or enumeration, [dcl.type.elab]) */
    for (SyntaxElement k : id[0].elements()) {
        /* [dcl.typedef]/2: "The defining-type-specifier-seq of the
           defining-type-id shall not define a class or enumeration if the
           alias-declaration is the declaration of a template-declaration";
           otherwise a class or enumeration may be defined (LLVM's
           MCSymbol: using NameEntryStorageTy = union { ... };
           TargetSubtargetInfo: using AntiDepBreakMode = enum { ... }) */
        if (may_define &&
            k.is(syntax_kind::class_specifier, syntax_kind::enum_specifier))
            continue;
        if (k.is(syntax_kind::class_specifier, syntax_kind::enum_specifier))
            return not_supported_because(
                n, "dcl.typedef", "a type defined or elaborated in this alias");
    }
    specified s;
    /* [dcl.spec.auto]/3 and [dcl.fct]/2: auto before a declarator with a
       trailing-return-type in an alias-declaration (using f = auto (*)() -> R) */
    if (id.size() == 2 && id[1].is(syntax_kind::abstract_declarator))
        placeholder_allowed = true;
    /* [ext:clang_ext_vector_type] also after the type-specifier */
    s.ext_vector.allowed =
        tokens.files.behavior.has(extension::clang_ext_vector_type);
    VTRY(r, decl_specifier_seq(id[0], s, false));
    if (s.ext_vector.given())
        g.ext_vector = s.ext_vector;
    if (!s.has_type || (s.declares_enumeration && !may_define) || s.typedef_ ||
        s.static_ || s.extern_ || s.inline_ || s.constexpr_ || s.gnu_flags ||
        s.aligned)
        return not_supported_because(n, "dcl.typedef",
                                     "these specifiers in this alias");
    type = s.type;
    if (id.size() == 2) {
        declarator_meaning m;
        r = declarator(current_declaration, id[1], type, m);
        if (r == analysis_result::well_formed && m.has_id)
            return not_supported_because(
                n, "dcl.name", "an alias type-id that declares a name");
        if (r != analysis_result::well_formed)
            return r;
    }
    if ((g.mode || g.vector_bytes) && depends_on_template_parameter(type))
        return not_supported_because(
            n, "ext.gnu",
            "a mode or vector_size attribute on a dependent type");
    if (g.mode) {
        VTRY_SET(r, gnu_mode_type(n, g.mode, type));
    }
    if (g.vector_bytes) {
        VTRY_SET(r, gnu_vector_type(n, g.vector_bytes, type));
    }
    if (g.ext_vector.given()) {
        VTRY_SET(r, clang_ext_vector_type(n, g, type));
    }
    VTRY_SET(r, typedef_name_alignment(n, type, g.aligned,
                                       typedef_alignment_of(s, type),
                                       alias.alignment));
    return alias;
}

void semantic_analysis::set_typedef_alignment(entity_index declared,
                                              uint32_t alignment)
{
    if (!alignment)
        return;
    entity &named = entity_table[declared];
    if (named.kind == entity_kind::typedef_name)
        named.set(&entity_details::alignment, alignment);
    else if (named.kind == entity_kind::class_type ||
             named.kind == entity_kind::enumeration)
        named.set(&entity_details::self_typedef_alignment, alignment);
}

entity_index semantic_analysis::make_typedef_name(entity_index scope,
                                                  uint32_t name,
                                                  qualified_type type)
{
    entity_index e = entity_table.make(entity_kind::typedef_name, name, scope);
    entity_table[e].type = type;
    entity_table[e].defined = true;
    entity_table.bind(scope, name, e);
    return e;
}

Analysed<semantic_analysis::TypedefMeaning>
semantic_analysis::typedef_declarator(SyntaxRef declaration, token_index id,
                                      qualified_type type, const specified &s,
                                      uint64_t aligned)
{
    TypedefMeaning t{id, type, 0};
    VTRY(r, typedef_name_alignment(declaration, type, aligned,
                                   typedef_alignment_of(s, type), t.alignment));
    return t;
}

/*
 * [ext:gnu_attributes] [impl.clang] aligned below its own alignment on the
 * typedef-name that a declaration gives the unnamed class it defines
 * (<bits/link.h>'s La_x86_64_vector): the class has no other name, so the
 * alignment is made its own.  Its members and size are laid out already,
 * and the size stays a multiple of the smaller power of two.
 */
void semantic_analysis::lower_unnamed_class_alignment(qualified_type type,
                                                      uint64_t asked)
{
    const struct type &record = type_table[type.unqualified()];
    if (type.cv() || record.kind != type_kind::class_type)
        return;
    entity &named = entity_table[record.entity];
    if (named.name || named.details().linkage_name || !named.defined ||
        asked >= named.details().alignment)
        return;
    named.set(&entity_details::alignment, static_cast<uint32_t>(asked));
}

/*
 * [ext:gnu_attributes] aligned on a typedef-name changes the alignment of
 * the type through that name (a type the type table does not tell apart
 * from the aliased one): asked is the declaration's attribute, inherited
 * that of a typedef-name it names; 0 where the type's own says the same
 * (linux/types.h's __u128, __aligned_u64).  A smaller one than the type's
 * own (clang lets a typedef decrease it) is not supported, except for a
 * vector's (<xmmintrin.h>'s __m128_u, aligned(1)): only the unaligned loads
 * and stores through a packed struct of clang's headers name it, whose
 * members are packed whatever it says: taken as the type's own.
 */
analysis_result semantic_analysis::typedef_name_alignment(SyntaxRef at,
                                                          qualified_type type,
                                                          uint64_t asked,
                                                          uint32_t inherited,
                                                          uint32_t &alignment)
{
    alignment = 0;
    if (type_table[type.unqualified()].kind == type_kind::function)
        return analysis_result::well_formed;
    if (asked) {
        uint64_t natural = alignment_of_type(type);
        if (asked < natural &&
            !is_vector_kind(type_table[type.unqualified()].kind))
            return not_supported_because(
                at, "ext.gnu", "a typedef alignment below the type's own");
        if (asked > natural)
            alignment = static_cast<uint32_t>(asked);
    }
    if (inherited > alignment)
        alignment = inherited;
    return array_element_alignment(at, type, alignment);
}

analysis_result semantic_analysis::alias_declaration(AliasDeclaration n)
{
    /* (a member alias goes the class's way; one at block scope in a
       member function's body is a local typedef, [dcl.typedef]/2) */
    if (defining_class && !function_state.active)
        return not_supported_because(n, "class.mem",
                                     "an alias-declaration in a class here");
    VTRY_VALUE(alias, alias_type(n, true));
    entity_index declared = 0;
    analysis_result r = declare(
        n, alias.name, entity_kind::typedef_name, alias.type,
        alias.specifiers(), exception_specification{}, false, false, declared);
    if (r == analysis_result::well_formed)
        set_typedef_alignment(declared, alias.alignment);
    last_declared = declared;
    return r;
}

/* [dcl.attr.fallthrough]/1, [dcl.attr.likelihood]/1: the token of a
   standard fallthrough, likely or unlikely among the tokens [first, end) of
   attributes, else 0; these "may be applied to" a null statement, a label
   or a statement only (clang: "cannot be applied to a declaration") */
token_index semantic_analysis::statement_only_attribute(token_index first,
                                                        token_index end) const
{
    for (token_index t = first; t < end; t++) {
        if (tokens[t].kind != token_kind::identifier)
            continue;
        if (!standard_attribute_token(t, first, "fallthrough") &&
            !standard_attribute_token(t, first, "likely") &&
            !standard_attribute_token(t, first, "unlikely"))
            continue;
        return t;
    }
    return 0;
}

/* whether token t, which is no earlier than first, spells the unscoped
   attribute-token NAME (not gnu::NAME, not a namespace) */
bool semantic_analysis::standard_attribute_token(token_index t,
                                                 token_index first,
                                                 const char *name) const
{
    if (tokens[t].kind != token_kind::identifier || t <= first)
        return false;
    owned_buffer spelling;
    tokens.spelling(t, spelling.get());
    size_t length = strlen(name);
    return spelling.size() == length &&
           !memcmp(spelling.data(), name, length) &&
           !is_operator(tokens[t - 1], preprocessing_op_or_punc::COLON_COLON) &&
           !is_operator(tokens[t + 1], preprocessing_op_or_punc::COLON_COLON);
}

/*
 *     simple-declaration:
 *         decl-specifier-seq init-declarator-list_opt ;
 *         attribute-specifier-seq decl-specifier-seq init-declarator-list ;
 *         attribute-specifier-seq_opt decl-specifier-seq ref-qualifier_opt [ identifier-list ] initializer ;
 *
 * At global namespace scope, the declarations S1 of doc/PLAN-cxx-sema.md
 * has rules for: declarators with no initializer, no attributes.
 */
analysis_result semantic_analysis::simple_declaration(SyntaxRef n)
{
    uint32_t k = 0;
    while (k < n.size() && !n[k].is_token()) {
        if (gnu_or_without_effect(n[k]) ||
            n[k].is(syntax_kind::alignment_specifier)) {
            k++;
            continue;
        }
        if (n[k].is(syntax_kind::attribute_specifier_seq)) {
            bool ok = true;
            for (SyntaxElement e : n[k].elements())
                if (!gnu_or_without_effect(e) &&
                    !e.is(syntax_kind::alignment_specifier))
                    ok = false;
            if (ok) {
                k++;
                continue;
            }
        }
        break;
    }
    SyntaxTail tail(n, k);
    if (k >= n.size() || !tail[0].is(syntax_kind::decl_specifier_seq)) {
        /* [dcl.attr.fallthrough]/1, [dcl.attr.likelihood]/1: these
           attribute-tokens "may be applied to" a null statement, a label or
           a statement; clang: "'fallthrough' attribute cannot be applied to
           a declaration" */
        token_index attributes_end = n.end_token();
        for (uint32_t i = k; i < n.size(); i++)
            if (n[i].is(syntax_kind::decl_specifier_seq)) {
                attributes_end = n[i].first_token();
                break;
            }
        if (token_index t =
                statement_only_attribute(n.first_token(), attributes_end))
            return ill_formed_at_token(
                t, "this attribute cannot be applied to a declaration",
                "dcl.attr");
        return not_supported_because(
            n, "dcl.attr",
            "leading attributes that are not ones without effect");
    }
    return init_declarators(n, tail[0], false);
}

/* [ext:gnu_attributes] the number of gnu-attribute-specifiers (or
   attribute-specifier-seqs of them alone) a declaration begins with: GCC
   applies them to the declaration, as the decl-specifier-seq's */
uint32_t semantic_analysis::leading_gnu_attributes(SyntaxRef n) const
{
    uint32_t k = 0;
    while (k < n.size() && !n[k].is_token() && gnu_or_without_effect(n[k]))
        k++;
    return k;
}

/* [ext:gnu_attributes] whether two abi_tag string-literals are the same tag
   (a member's declaration and its definition write it twice) */
bool semantic_analysis::same_abi_tag(token_index a, token_index b) const
{
    if (a == b)
        return true;
    owned_buffer x, y;
    tokens.spelling(a, x.get());
    tokens.spelling(b, y.get());
    return x.size() == y.size() && !memcmp(x.data(), y.data(), x.size());
}

/* GCC's attributes, or standard ones without effect
   (attributes_without_effect), which gnu_attribute_specifier passes over:
   [[nodiscard]] before libc++'s functions */
bool semantic_analysis::gnu_or_without_effect(SyntaxRef n) const
{
    GnuFlags flags;
    if (n.is(syntax_kind::attribute_specifier))
        return attributes_as_gnu(n, flags);
    if (!n.is(syntax_kind::attribute_specifier_seq))
        return only_gnu_attributes(tree, n);
    for (SyntaxElement c : n.elements()) {
        if (c.is_token())
            return false;
        if (!c.is(syntax_kind::gnu_attribute_specifier) &&
            !gnu_or_without_effect(c))
            return false;
    }
    return true;
}

/*
 * [dcl.fct.def.general]/1:
 *
 *     function-definition:
 *         attribute-specifier-seq_opt decl-specifier-seq_opt declarator virt-specifier-seq_opt function-body
 *         attribute-specifier-seq_opt decl-specifier-seq_opt declarator requires-clause function-body
 *
 * The declarator's type and name are analysed as a declaration's; the
 * function-body is not yet ([stmt]).
 */
analysis_result
semantic_analysis::function_definition(FunctionDefinition definition)
{
    if (!definition)
        return not_supported_because(current_declaration, "dcl.fct.def.general",
                                     "a missing function definition");
    SyntaxRef n = definition;
    uint32_t k = leading_gnu_attributes(n);
    SyntaxTail tail(n, k);
    if (k >= n.size())
        return not_supported_because(
            n, "dcl.fct.def.general",
            "a function definition with only attributes");
    /* [dcl.attr.grammar]/4: an attribute leading_gnu_attributes did not
       pass over appertains to the function, and there are no rules for
       what it changes */
    if (tail[0].is(syntax_kind::attribute_specifier_seq,
                   syntax_kind::attribute_specifier))
        return not_supported_because(
            n, "dcl.attr",
            "leading attributes that are not ones without effect");
    if (!tail[0].is(syntax_kind::decl_specifier_seq))
        /* [class.mem]/12: a constructor or destructor (or a conversion
           function) defined outside its class */
        return special_member_definition(n, k);
    bool constexpr_specified = false, inline_specified = false;
    if (tail.size() == 3 &&
        function_specifiers_only(tail[0], constexpr_specified, none_value,
                                 none_value, inline_specified))
        /* the same, constexpr or inline ([class.ctor]/1): a
           decl-specifier-seq of those alone has no type, so names no other
           function */
        return special_member_definition(n, k + 1);
    if (!n.size())
        return not_supported_because(n, "dcl.fct.def.general",
                                     "a function definition with no parts");
    VTRY(r, init_declarators(n, tail[0], true));
    entity_index f = last_declared;
    if (!f || entity_table[f].kind != entity_kind::function)
        return not_supported_because(
            n, "dcl.fct.def.general",
            "a function definition that declares no function");
    /* function-body: compound-statement, function-try-block, = delete ; a
       ctor-initializer and = default are not analysed yet */
    auto body = definition.function_body();
    if (body.deleted())
        return deleted_definition(n, f);
    if (body.defaulted())
        return defaulted_assignment_definition(n, f);
    if (!body.plain() && !(body.try_handlers() && !body.try_ctor_initializer()))
        return not_supported_because(n, "dcl.fct.def.general",
                                     "this form of function body");
    size_t unsupported_before = unsupported.size();
    analysis_result result = analyse_any_function_body(n, body);
    return defer_unsupported_body(n, f, unsupported_before, result);
}

/*
 * A static or inline function of a system header whose body analysis does
 * not support is left undefined, and a use of it is a refusal when lowered
 * (as an instantiated member function's, instantiated_member_body): clang
 * emits no code for one that nothing uses, and <immintrin.h> defines
 * hundreds of them over the __builtin_ia32_ functions vcc has no rules for.
 */
analysis_result semantic_analysis::defer_unsupported_body(SyntaxRef n,
                                                          entity_index f,
                                                          size_t before,
                                                          analysis_result r)
{
    if (r != analysis_result::unsupported || unsupported.size() <= before)
        return r;
    const entity &x = entity_table[f];
    if (x.linkage_of_name != linkage::internal && !x.inline_)
        return r;
    if (!in_system_header(n.first_token()))
        return r;
    body_failures.append(unsupported[before]);
    entity_table[f].set(&entity_details::unsupported_body,
                        static_cast<uint32_t>(body_failures.size()));
    entity_table[f].defined = false;
    unsupported.resize(before);
    return analysis_result::well_formed;
}

/*
 * [class.access]/6: "All access controls in [class.access] affect the
 * ability to access a class member name from a declaration of a particular
 * entity, including parts of the declaration preceding the name of the
 * entity being declared and, if the entity is a class, the
 * base-specifiers" and /7: "the declarator-id of a member defined outside
 * its class is in the class's scope for access": the decl-specifier-seq of
 * a member declared by a qualified declarator-id (`const C::P *C::f()`)
 * names private members of C as C's member does.  The class the first
 * declarator's qualified declarator-id nominates by identifiers (a class or
 * a typedef of one), 0 if there is none or the lookup is not as simple (the
 * declarator then reports it).
 */
entity_index
semantic_analysis::declarator_access_class(SyntaxRef declaration) const
{
    if (at_block_scope() || function_state.active || defining_class)
        return 0;
    DeclaratorParts first = DeclaratorParts::of_declaration(declaration);
    if (!first.qualifier())
        return 0;
    auto nested = first.id.qualified_id().nested_name_specifier();
    if (!nested)
        return 0;
    return qualifier_class(nested);
}

/* the class a nested-name-specifier of plain names nominates, as
   declarator_access_class (a qualified class-head-name's too), or 0; with
   a template-id among the names, the class of the plain names before it */
entity_index
semantic_analysis::qualifier_class(NestedNameSpecifier nested) const
{
    entity_index scope = 0;
    bool qualified = false;
    if (nested.global())
        qualified = true;
    for (auto part : nested.parts()) {
        /* a template-id (A::B<T>::m) or a decltype ends the plain prefix:
           the names after it are checked as in the last class found */
        if (!part.name.is_identifier() || !part.scoped)
            break;
        uint32_t name = tokens.identifier(part.name.token());
        lookup_result r;
        if (qualified)
            r = lookup_qualified(scope, name, lookup_filter::scopes);
        else
            r = lookup_unqualified(name, lookup_filter::scopes);
        if (r.ambiguous || r.unknown || !r.entity)
            return 0;
        entity_index e = r.entity;
        if (entity_table[e].kind == entity_kind::typedef_name) {
            const struct type &named =
                type_table[entity_table[e].type.unqualified()];
            if (named.kind != type_kind::class_type)
                return 0;
            e = named.entity;
        }
        if (entity_table[e].kind != entity_kind::class_type &&
            entity_table[e].kind != entity_kind::namespace_entity)
            return 0;
        scope = e;
        qualified = true;
    }
    if (!scope || entity_table[scope].kind != entity_kind::class_type)
        return 0;
    return scope;
}

/* The scope and name of an unqualified declarator-id at namespace scope
   (friend_function_head), empty elsewhere. */
semantic_analysis::class_head_context
semantic_analysis::declarator_function_name(SyntaxRef declaration)
{
    class_head_context named;
    if (function_state.active || defining_class || !is_namespace(current_scope))
        return named;
    SyntaxElement id = DeclaratorParts::of_declaration(declaration).id;
    if (!id)
        return named;
    token_index at = 0;
    if (id.is_identifier()) {
        at = id.token();
    } else if (id.is(syntax_kind::operator_function_id) &&
               id.operator_function_id().operator_keyword().is_token()) {
        name_operator_declarator(id);
        at = id.operator_function_id().operator_keyword().token();
    } else {
        return named;
    }
    named.scope = current_scope;
    named.name = tokens.identifier(at);
    return named;
}

/*
 * The declarators of a simple-declaration, or the one of a
 * function-definition.  [dcl.decl]/3: "Each init-declarator in a declaration
 * is analyzed separately as if it was in a declaration by itself."  The
 * declaration is ill-formed if one of them is, and unsupported if one is.
 */
analysis_result semantic_analysis::init_declarators(SyntaxRef declaration,
                                                    SyntaxRef specifiers,
                                                    bool definition)
{
    specified s;
    /* [basic.scope.pdecl]/7.1: "for a declaration of the form" class-key
       attribute-specifier-seq_opt identifier ; "the identifier is declared to
       be a class-name in the scope that contains the declaration" */
    sole_elaborated = 0;
    if (!definition && specifiers.size() == 1 &&
        specifiers[0].is(syntax_kind::elaborated_type_specifier)) {
        bool declarators = false;
        bool after = false;
        for (SyntaxElement c : declaration.elements()) {
            if (!c.is_token() && c.index() == specifiers) {
                after = true;
                continue;
            }
            if (after && !c.is(preprocessing_op_or_punc::SEMICOLON))
                declarators = true;
        }
        if (!declarators)
            sole_elaborated = specifiers[0].index();
    }
    placeholder_allowed = true;
    /* (a declaration nested in an initializer has its own) */
    scoped_value<qualified_type> deduced(declaration_deduced, qualified_type());
    scoped_value<bool> group(placeholder_group, false);
    /* (a template's declaration being substituted keeps its context) */
    entity_index declarator_context = declarator_access_class(declaration);
    if (!declarator_context)
        declarator_context = access_class;
    scoped_value<entity_index> member_context(access_class, declarator_context);
    scoped_value<class_head_context> function_context(
        friend_function_head, declarator_function_name(declaration));
    /* [dcl.type.class.deduct]/1: a placeholder for a deduced class type
       (C b(args); or O::C b(args);) */
    analysis_result r = analysis_result::well_formed;
    bool ctad_done = false;
    /* the closures kept for a deduction's lambda-expressions live until the
       declaration, whose initializer analyses them again, is done */
    struct closure_reuse_scope {
        semantic_analysis &sa;
        entity_index saved;
        explicit closure_reuse_scope(semantic_analysis &a)
            : sa(a), saved(a.closure_reuse)
        {
        }
        ~closure_reuse_scope()
        {
            if (sa.closure_reuse != saved) {
                size_t kept = 0;
                for (size_t i = 0; i < sa.member_closures.size(); i++)
                    if (sa.member_closures[i].member != sa.closure_reuse)
                        sa.member_closures[kept++] = sa.member_closures[i];
                sa.member_closures.resize(kept);
            }
            sa.closure_reuse = saved;
        }
    } reuse_scope(*this);
    /* [expr.prim.lambda.closure]/1: a lambda-expression of a declaration's
       initializer outside a function body, which the overload resolution of
       the initialization analyses again (a trial per candidate), is one
       closure type: kept for the declaration */
    if (!function_state.active && !closure_reuse && !instantiation_depth)
        closure_reuse = entity_index{declaration.index().index() | 0x80000000u};
    if (!definition && specifiers.size() == 1 && declaration.size() >= 3) {
        template_ref ct = 0;
        if (specifiers[0].is_identifier()) {
            lookup_result found = lookup_unqualified(
                tokens.identifier(specifiers[0].token()), lookup_filter::any);
            ct = class_template_for_deduction(found.unknown_entity);
        } else if (specifiers[0].is(syntax_kind::simple_type_specifier) &&
                   specifiers[0].size() == 2 &&
                   specifiers[0][0].is(syntax_kind::nested_name_specifier) &&
                   specifiers[0][1].is_identifier()) {
            nominated_scope ns;
            if (nested_name_specifier(specifiers[0][0].index()).into(ns) ==
                analysis_result::well_formed) {
                uint32_t nm = tokens.identifier(specifiers[0][1].token());
                entity_index held = 0;
                if (is_namespace(ns.entity))
                    held =
                        lookup_in_namespace(ns.entity, nm, lookup_filter::any)
                            .unknown_entity;
                else if (is_class_entity(ns.entity))
                    held = entity_table.find(ns.entity, nm);
                ct = class_template_for_deduction(held);
            }
        }
        if (ct && !function_templates[ct].is_alias) {
            uint32_t spec_at = 0;
            while (spec_at < declaration.size() &&
                   !(declaration[spec_at].is(syntax_kind::decl_specifier_seq) &&
                     declaration[spec_at].index() == specifiers))
                spec_at++;
            if (spec_at + 1 < declaration.size() &&
                declaration[spec_at + 1].is(syntax_kind::init_declarator) &&
                declaration[spec_at + 1].size() == 2 &&
                declaration[spec_at + 1][0].is_identifier() &&
                declaration[spec_at + 1][1].is(
                    syntax_kind::initializer, syntax_kind::braced_init_list,
                    syntax_kind::brace_or_equal_initializer)) {
                entity_index deduced_c = 0;
                /* a lambda-expression among the arguments is one closure
                   for the deduction and the initialization
                   ([expr.prim.lambda.closure]/1: one closure type per
                   lambda-expression evaluated) */
                closure_reuse = entity_index{
                    declaration[spec_at + 1].index().index() | 0x80000000u};
                r = deduced_class(declaration[spec_at + 1][1].index(), ct,
                                  deduced_c);
                if (r == analysis_result::well_formed && deduced_c) {
                    s.type = entity_table[deduced_c].type;
                    s.has_type = true;
                    ctad_done = true;
                }
            }
        }
    }
    /* [ext:clang_ext_vector_type] a typedef's, applied by
       declare_with_initializer */
    s.ext_vector.allowed = true;
    if (!ctad_done && r == analysis_result::well_formed)
        r = decl_specifier_seq(specifiers, s, false);
    sole_elaborated = 0;
    if (r != analysis_result::well_formed)
        return r;
    uint32_t first = 0;
    while (first < declaration.size() &&
           !(declaration[first].is(syntax_kind::decl_specifier_seq) &&
             declaration[first].index() == specifiers)) {
        /* [dcl.align]/1, [ext:gnu_attributes] before the decl-specifier-seq */
        auto apply_lead = [&](SyntaxElement elem) -> analysis_result {
            if (elem.is(syntax_kind::alignment_specifier)) {
                uint64_t a = 0;
                VTRY(ar, alignment_specifier(elem.alignment_specifier(), a));
                if (a > s.aligned)
                    s.aligned = static_cast<uint32_t>(a);
                if (a > s.alignas_lead)
                    s.alignas_lead = a;
                return analysis_result::well_formed;
            }
            return gnu_attribute_specifier(elem, s);
        };
        if (declaration[first].is(syntax_kind::attribute_specifier_seq)) {
            for (SyntaxElement e : declaration[first].elements()) {
                VTRY_SET(r, apply_lead(e));
            }
        } else {
            VTRY_SET(r, apply_lead(declaration[first]));
        }
        first++;
    }
    owned_array<SyntaxElement> items;
    for (uint32_t i = first + 1; i < declaration.size(); i++) {
        SyntaxElement c = declaration[i];
        if (c.is(syntax_kind::function_body, syntax_kind::function_try_block))
            break;
        /* [dcl.decl]/4: a function template's trailing requires-clause,
           checked at deduction (template_constraints_satisfied); a member
           of a class template defined outside it repeats its declaration's */
        if ((instantiating || template_member_scope) &&
            c.is(syntax_kind::requires_clause))
            continue;
        /* [dcl.decl]/4: "The optional requires-clause in an init-declarator
           or member-declarator shall be present only if the declarator
           declares a templated function."  Outside every template, nothing
           is templated ([temp.pre]/8) but an abbreviated function
           template ([dcl.fct]/22) */
        if (c.is(syntax_kind::requires_clause) &&
            !abbreviated_function(declaration))
            return ill_formed(c,
                              "a requires-clause on a declarator that "
                              "declares no templated function",
                              "dcl.decl");
        /* [dcl.struct.bind]/1: ref-qualifier_opt [ identifier-list ] */
        if (c.is(preprocessing_op_or_punc::LEFT_BRACKET,
                 preprocessing_op_or_punc::AMPERSAND,
                 preprocessing_op_or_punc::AMPERSAND_AMPERSAND))
            return structured_binding_declaration(declaration, i, s,
                                                  none_value);
        /* a declarator that is only its identifier is the token */
        if (c.is_token()) {
            if (tokens[c.token()].kind != token_kind::identifier)
                break;
            items.append(c);
            continue;
        }
        if (c.is(syntax_kind::init_declarator_list,
                 syntax_kind::member_declarator_list)) {
            for (uint32_t k = 0; k < c.size(); k++) {
                SyntaxElement item = c[k];
                if (!item.is_token() || item.is_identifier())
                    items.append(item);
            }
        } else {
            items.append(c);
        }
    }
    /* [dcl.pre]/5: "the optional init-declarator-list can be omitted only
       when declaring a class or enumeration": the decl-specifier-seq has
       neither (it would be unsupported), and [ext.clang] clang accepts it with
       a warning */
    /* [dcl.constexpr]/1: "The constexpr specifier shall be applied only
       to the definition of a variable or variable template or the
       declaration of a function or function template" */
    if (items.empty() && s.constexpr_)
        return ill_formed(declaration,
                          "the constexpr specifier shall be applied only to "
                          "the definition of a variable or variable template "
                          "or the declaration of a function or function "
                          "template",
                          "dcl.constexpr");
    if (items.empty() && s.declares_class) {
        /* [dcl.pre]/5: a class declared: a storage class or other
           specifier with it is [dcl.pre]/5's "ill-formed" or clang's
           warning, not analysed */
        bool anonymous = declares_unnamed_class(specifiers);
        if (s.typedef_ ||
            (s.static_ && !(anonymous && is_namespace(current_scope))) ||
            s.extern_ || s.inline_ || s.constexpr_ || s.type.cv())
            return not_supported_because(
                declaration, "dcl.pre",
                "a storage class or qualifier on an unnamed class declaration");
        /* [class.union.anon]/1: an anonymous union declares an unnamed
           object (an unnamed struct so, clang's extension); in a
           namespace, a static one is a variable ([class.union.anon]/3) */
        if (anonymous) {
            if (is_namespace(current_scope) ||
                entity_table[current_scope].kind == entity_kind::block_scope)
                return anonymous_union_member(current_scope, declaration, s,
                                              Access::public_);
            return not_supported_because(
                declaration, "class.union.anon",
                "an unnamed union outside a namespace, block or class");
        }
        return analysis_result::well_formed;
    }
    if (items.empty())
        return extension_used(diagnostic_id::sema_no_declarator,
                              declaration.first_token());
    placeholder_group = items.size() > 1 && contains_placeholder(s.type);
    analysis_result result = analysis_result::well_formed;
    /* [dcl.type.class.deduct]/1: C b(args) with other decl-specifiers
       (static C b{x};) or several declarators: deduced for each */
    const qualified_type written_type = s.type;
    template_ref deduced_template = 0;
    if (!definition && !ctad_done) {
        if (entity_index named = placeholder_class_template(written_type))
            deduced_template = class_template_for_deduction(named);
    }
    if (deduced_template && function_templates[deduced_template].is_alias)
        deduced_template = 0;
    qualified_type first_deduced;
    for (SyntaxElement item : items) {
        s.type = written_type;
        if (deduced_template && item.is(syntax_kind::init_declarator) &&
            item.size() == 2 && item[0].is_identifier() &&
            item[1].is(syntax_kind::initializer, syntax_kind::braced_init_list,
                       syntax_kind::brace_or_equal_initializer)) {
            entity_index deduced_c = 0;
            closure_reuse = entity_index{item.index().index() | 0x80000000u};
            r = deduced_class(item[1].index(), deduced_template, deduced_c);
            if (r == analysis_result::ill_formed)
                return r;
            if (r == analysis_result::well_formed && deduced_c) {
                s.type =
                    add_cv(entity_table[deduced_c].type, written_type.cv());
                /* [dcl.spec.auto]/[dcl.type.class.deduct]: the same
                   specialization for every declarator */
                if (first_deduced.unqualified() && !(s.type == first_deduced))
                    return ill_formed(item,
                                      "the deduced class types of the "
                                      "declarators differ",
                                      "dcl.spec.auto");
                first_deduced = s.type;
            } else if (r != analysis_result::well_formed) {
                return r;
            }
        }
        r = init_declarator(declaration, item, s, definition);
        if (r == analysis_result::ill_formed)
            result = r;
        else if (r == analysis_result::unsupported &&
                 result == analysis_result::well_formed)
            result = r;
    }
    return result;
}

/* [dcl.init]/12: variable e of type type, defined without an initializer
   (a static data member's declaration in its class too):
   default-initialized; constructed is set when a constructor does it */
/* [dcl.stc]/1: "If thread_local appears in any declaration of a variable it
   shall be present in all declarations of that entity" */
analysis_result semantic_analysis::thread_local_mismatch(SyntaxRef declaration)
{
    return ill_formed(declaration,
                      "thread_local shall be present in all declarations of "
                      "a variable that has it",
                      "dcl.stc");
}

analysis_result semantic_analysis::dynamic_constinit(SyntaxRef declaration)
{
    return ill_formed(declaration,
                      "a variable declared with the constinit specifier "
                      "shall have constant initialization",
                      "dcl.constinit");
}

/*
 * [dcl.constinit]/2: "If a variable declared with the constinit specifier
 * has dynamic initialization, the program is ill-formed."
 * [basic.start.static]/2: constant initialization is what the evaluator
 * finds constant; its value then is the initializer, which lowering emits as
 * data.  What is not known to be constant is not claimed either way.
 */
analysis_result semantic_analysis::constant_initialized(
    SyntaxRef declaration, qualified_type type, initialized_value &value)
{
    qualified_type element = type;
    while (type_table[element.unqualified()].kind == type_kind::array)
        element = type_table[element.unqualified()].operand;
    const type_kind kind = type_table[type.unqualified()].kind;
    const type_kind element_kind = type_table[element.unqualified()].kind;
    const bool object = !(element == type) ||
                        element_kind == type_kind::class_type ||
                        element_kind == type_kind::pointer ||
                        element_kind == type_kind::pointer_to_member ||
                        element_kind == type_kind::complex;
    if (value.evaluation != constness::constant && value.node) {
        /* (a reference stays as analysis left it: the evaluator takes one
           bound to what another reference names for constant) */
        if (object) {
            /* (an object the analysis takes for no constant may be one:
               [expr.const]/5's temporaries within the evaluation) */
            uint32_t data = 0;
            constness c = evaluate_variable(type, value.node,
                                            semantics[value.node].at, data);
            value.evaluation = c;
            if (c == constness::constant && data)
                value.node = data;
        } else if (value.evaluation == constness::unknown &&
                   kind != type_kind::lvalue_reference &&
                   kind != type_kind::rvalue_reference) {
            constant_value v;
            bool constant = false;
            VTRY(r, evaluate_constant(declaration, value.node, v, constant));
            if (constant) {
                expression_meaning folded;
                folded.type = semantics[value.node].type;
                folded.category = value_category::prvalue;
                evaluated_meaning(folded, v);
                value.node = expression_node(semantic_kind::constant, folded,
                                             semantics[value.node].at);
                value.evaluation = constness::constant;
                value.value = folded.value;
            }
        }
    }
    if (value.evaluation == constness::not_constant)
        return dynamic_constinit(declaration);
    if (value.evaluation != constness::constant)
        return not_supported_because(
            declaration, "dcl.constinit",
            "constinit initialization not known to be constant");
    return analysis_result::well_formed;
}

analysis_result semantic_analysis::default_initialize_variable(
    SyntaxRef declaration, entity_index e, qualified_type type,
    bool constexpr_variable, bool &constructed)
{
    /* [dcl.init]/12: "If no initializer is specified for an object,
       the object is default-initialized"; [dcl.init]/7.1: "If T is a
       (possibly cv-qualified) class type, constructors are considered.
       The applicable constructors are enumerated ([over.match.ctor]),
       and the best one for the initializer () is chosen through
       overload resolution" */
    qualified_type object = element_type(type);
    entity_index record = element_class(object);
    /* [temp.inst]/2: the object's class is instantiated, an array's
       elements' too, before its constructors are asked for */
    require_complete(record);
    if (is_class_entity(record) && default_constructor_deleted(record)) {
        /* C++03 has no deleted functions: the implicit default
           constructor's definition is ill-formed ([class.ctor]/7 there),
           reported at the class */
        if (!tokens.files.behavior.has(language_feature::rvalue_references))
            return not_supported_because(
                declaration, "class.default.ctor",
                "a deleted default constructor before C++11");
        return ill_formed(declaration,
                          "the defaulted default constructor is defined "
                          "as deleted",
                          "class.default.ctor");
    }
    if (is_class_entity(record) && has_constructors(record) &&
        !trivial_defaulted_default_constructor(record)) {
        /* [dcl.init]/7.2: "If T is an array type, each element is
           default-initialized": one element's construction, which the
           lowering repeats for each, first to last, the elements of an
           array of arrays as one sequence ([dcl.array]/6) */
        const struct type array = type_table[type.unqualified()];
        if (!(object == type) && (!array.bound_known || !array.bound))
            return not_supported_because(declaration, "dcl.init",
                                         "default construction of this array");
        owned_array<expression_meaning> none;
        initialized_value value;
        /* a constructor body instantiated here leaves the claims of what
           follows their place */
        scoped_value place(claim_place);
        scoped_value claims(claim_scope);
        VTRY(r, construct(declaration, object, none, 0, value));
        /* (an implicit constructor's default member initializers may use
           a member before its lifetime, which the evaluator does not
           see: unless they name nothing, `uint32_t bits_ = 0;`) */
        bool written = false;
        for (entity_index k : constructors_of(record))
            if (!entity_table[k].implicit &&
                type_table[entity_table[k].type.unqualified()]
                        .parameter_count ==
                    entity_table[k].details().default_arguments)
                written = true;
        if (constexpr_variable && entity_table[e].automatic && !written &&
            !default_initializers_name_nothing(record))
            return not_supported_because(
                declaration, "dcl.init",
                "a constexpr local default-initialized by an implicit "
                "constructor");
        /* [basic.start.static]/2: constant initialization for a static
           variable default-initialized by a constexpr constructor */
        if ((!entity_table[e].automatic || constexpr_variable) && value.node) {
            uint32_t data = 0;
            constness c = constness::unknown;
            /* [class.default.ctor]/4: a constructor of a class with
               virtual bases is not constexpr */
            if (!entity_table[record].details().virtual_base_count)
                c = evaluate_variable(object, value.node,
                                      semantics[value.node].at, data, e);
            /* each element's value, an array's elements alike */
            if (c == constness::constant && data && !(object == type))
                data = repeated_value(type, data, semantics[value.node].at);
            if (c == constness::constant && data)
                value.node = data;
            /* [dcl.constinit]/2: static initialization only if the
               evaluator ran the constructor */
            if (entity_table[e].constinit_ && c == constness::not_constant)
                return dynamic_constinit(declaration);
            if (entity_table[e].constinit_ && c != constness::constant)
                return not_supported_because(
                    declaration, "dcl.constinit",
                    "constinit initialization not known to be constant");
            if (c != constness::constant && constexpr_variable) {
                /* (a constexpr variable whose initialization is not
                   followed is not known to be unusable) */
                entity_table[e].usable = constness::unknown;
                return not_supported_because(
                    declaration, "dcl.init",
                    "a constexpr initialization that is not followed");
            }
            /* [expr.const]/3: a constexpr variable is usable in constant
               expressions; the evaluator reads the object's value from
               its definition, as for an initialized class object */
            if (constexpr_variable) {
                entity_table[e].usable = constness::unknown;
                entity_table[e].constexpr_ = true;
            }
        }
        entity_table[e].definition = value.node;
        constructed = true;
    }
    return analysis_result::well_formed;
}

/*
 * [basic.start.static]/2: "Constant initialization is performed if a variable
 * or temporary object with static or thread storage duration is
 * constant-initialized": a variable that is neither constexpr nor constinit,
 * made by constructors, is one where the evaluator finds the construction
 * constant.  Its value is then data; otherwise it stays dynamic.
 */
void semantic_analysis::constant_construction(entity_index variable,
                                              qualified_type type,
                                              initialized_value &value)
{
    if (entity_table[variable].automatic || !value.node ||
        value.evaluation == constness::constant)
        return;
    /* one construction, or an array's list of them */
    const semantic_kind made = semantics[value.node].kind;
    const bool array = type_table[type.unqualified()].kind == type_kind::array;
    if (made != semantic_kind::construct &&
        !(array && made == semantic_kind::initializer_list))
        return;
    const entity_index record = element_class(element_type(type));
    /* [class.default.ctor]/4: a constructor of a class with virtual bases
       is not constexpr */
    if (!is_class_entity(record) ||
        entity_table[record].details().virtual_base_count)
        return;
    uint32_t data = 0;
    if (evaluate_variable(type, value.node, semantics[value.node].at, data,
                          variable) != constness::constant ||
        !data)
        return;
    value.node = data;
    value.evaluation = constness::constant;
}

/*
 * One init-declarator: its declarator, the name it declares, and the
 * initializer.  [basic.scope.pdecl]/1: "The point of declaration for a name
 * is immediately after its complete declarator and before its initializer
 * (if any)".
 */
analysis_result semantic_analysis::init_declarator(SyntaxRef declaration,
                                                   SyntaxElement item,
                                                   const specified &s,
                                                   bool definition)
{
    SyntaxElement d = item;
    SyntaxElement init;
    bool initialized = false;
    if (item.is(syntax_kind::init_declarator, syntax_kind::member_declarator)) {
        if (item.size() != 2 || item[1].is(syntax_kind::requires_clause))
            return not_supported_because(
                item.index(), "dcl.decl",
                "an init-declarator with a requires-clause or extra parts");
        d = item[0];
        init = item[1];
        initialized = true;
    }
    /* [ext:gnu_attributes] a namespace-scope function's enable_if
       conditions on its parameters are evaluated per call
       (enable_if_declared), as a constructor's (abseil's ABSL_BAD_CALL_IF)
       */
    bool namespace_function = !function_state.active && !defining_class;
    /* (only beside unavailable, the overload no call may choose: any other
       condition on the parameters is not analysed) */
    if (namespace_function) {
        bool unavailable = false;
        for (token_index t = declaration.first_token();
             t < declaration.end_token() && !unavailable; t++) {
            if (tokens[t].kind != token_kind::identifier)
                continue;
            size_t length = 0;
            const char *text = identifier_text(tokens.identifier(t), &length);
            unavailable =
                text && length == 11 && !memcmp(text, "unavailable", 11);
        }
        namespace_function = unavailable;
    }
    size_t pending = pending_enable_ifs.size();
    analysis_result r = analysis_result::well_formed;
    {
        scoped_value<bool> deferral(enable_if_deferral_allowed,
                                    enable_if_deferral_allowed ||
                                        namespace_function);
        r = declare_with_initializer(declaration, d, init, initialized, s,
                                     definition);
    }
    if (namespace_function && pending_enable_ifs.size() != pending) {
        /* (only beside unavailable, the overload no call may choose: any
           other condition on the parameters is not analysed) */
        if (r == analysis_result::well_formed && last_declared &&
            entity_table[last_declared].kind == entity_kind::function)
            enable_if_declared(declaration, last_declared);
        else
            pending_enable_ifs.resize(pending);
    }
    return r;
}

analysis_result semantic_analysis::declare_with_initializer(
    SyntaxRef declaration, SyntaxElement d, SyntaxElement init,
    bool initialized, const specified &s, bool definition,
    optional<const expression_meaning &> supplied)
{
    last_declared = 0;
    scoped_value<bool> constant_declarator(declarator_constant,
                                           s.constexpr_ || s.constinit_);
    qualified_type type = s.type;
    declarator_meaning m;
    m.ext_vector.allowed = s.ext_vector.allowed;
    m.alignas_allowed = true;
    function_cv = cv_none;
    function_ref = RefQualifier::none;
    /* the parameters of this declarator's function declarator, if it has
       one (function sets them) */
    function_parameters.clear();
    /* [ext:clang_vla] an automatic variable's array bounds may be run-time
       values */
    bool variable_length = function_state.active && !s.static_ && !s.extern_ &&
                           !s.typedef_ && !s.constexpr_ &&
                           !s.cxx_thread_local && !s.c11_thread_local;
    analysis_result r = analysis_result::well_formed;
    {
        scoped_value<bool> run_time(variable_length_declarator,
                                    variable_length);
        VTRY_SET(r, declarator(declaration, d, type, m));
    }
    /* [dcl.align]/1: "An alignment-specifier may be applied to a variable
       or to a class data member, ... It shall not be applied to a typedef,
       ... " (clang: only variables, data members and tag types) */
    if (m.alignas_suffix &&
        (s.typedef_ ||
         type_table[type.unqualified()].kind == type_kind::function))
        return ill_formed(declaration,
                          "an alignment-specifier applies only to "
                          "variables, data members and tag types",
                          "dcl.align");
    /* [dcl.align]/5: "The combined effect of all alignment-specifiers in a
       declaration shall not specify an alignment that is less strict than
       the alignment that would be required for the entity being declared
       if all alignment-specifiers appertaining to it were omitted" */
    uint64_t asked = s.alignas_lead;
    if (m.alignas_suffix_value > asked)
        asked = m.alignas_suffix_value;
    if (asked) {
        qualified_type element = type;
        while (type_table[element.unqualified()].kind == type_kind::array)
            element = type_table[element.unqualified()].operand;
        const struct type &record = type_table[element.unqualified()];
        uint64_t natural = 0;
        if (record.kind == type_kind::class_type)
            natural = entity_table[record.entity].details().alignment;
        else if (record.kind == type_kind::fundamental &&
                 record.fundamental != fundamental_type::builtin_va_list &&
                 record.fundamental != fundamental_type::builtin_va_list_tag)
            natural = alignment_of_type(element);
        if (natural && asked < natural)
            return ill_formed(declaration,
                              "the alignment requested is less than the "
                              "minimum alignment of the type",
                              "dcl.align");
    }
    if (has_variable_bound(type)) {
        VTRY_SET(r, variable_length_declaration(declaration, type,
                                                variable_length, initialized));
    }
    if (!m.has_id)
        return not_supported_because(declaration, "dcl.meaning",
                                     "a declarator that declares no name");
    bool has_default_arguments = false;
    for (const parameter_meaning &p : function_parameters)
        if (p.default_argument)
            has_default_arguments = true;
    /* [dcl.fct.default]/6: "Except for member functions of class
       templates, the default arguments in a member function definition
       that appears outside of the class definition are added to the set of
       default arguments provided by the member function declaration in the
       class definition": a member of a class that is no template's
       (default_arguments, analysed as the class's own) */
    const entity &qualifier_class = entity_table[m.qualifier];
    bool added_member_defaults =
        m.qualifier && has_default_arguments &&
        qualifier_class.kind == entity_kind::class_type &&
        qualifier_class.defined && !qualifier_class.instantiation &&
        !qualifier_class.held_by_template;
    if (m.qualifier && has_default_arguments && !added_member_defaults) {
        /* what calls of the member have is not known */
        lookup_result found = lookup_qualified(
            m.qualifier, tokens.identifier(m.id), lookup_filter::any);
        if (found.entity &&
            entity_table[found.entity].kind == entity_kind::function) {
            owned_array<entity_index> set;
            overload_set(found.entity, set);
            for (entity_index f : set)
                entity_table[f].unknown_defaults = true;
        }
        return not_supported_because(
            declaration, "dcl.fct.default",
            "default arguments on a redeclared function here");
    }
    if (tokens.files.behavior.microsoft_extensions && s.declares_class) {
        /* Microsoft's class-virt-specifiers, struct X sealed { }: the
           parser takes the word for a declarator-id */
        owned_buffer spelling;
        tokens.spelling(m.id, spelling.get());
        if ((spelling.size() == 6 && !memcmp(spelling.data(), "sealed", 6)) ||
            (spelling.size() == 8 && !memcmp(spelling.data(), "abstract", 8)))
            return not_supported_because(
                declaration, "dcl.type.elab",
                "a sealed or abstract class specifier");
    }
    /* [ext:gnu_attributes] the declaration's and the declarator's */
    uint64_t aligned = m.aligned;
    if (s.aligned > aligned)
        aligned = s.aligned;
    GnuFlags gnu_flags = (m.gnu_flags | s.gnu_flags)
                             .without(GnuFlag::aligned | GnuFlag::packed |
                                      GnuFlag::mode | GnuFlag::vector_size);
    if (m.mode) {
        /* mode: the type of a typedef-name or of a variable */
        if (m.qualifier || m.qualified_namespace)
            return not_supported_because(
                declaration, "ext.gnu", "a mode attribute on a qualified name");
        r = gnu_mode_type(declaration, m.mode, type);
        if (r != analysis_result::well_formed)
            return r;
    }
    if (m.vector_bytes) {
        if (m.qualifier || m.qualified_namespace)
            return not_supported_because(
                declaration, "ext.gnu",
                "a vector_size attribute on a qualified name");
        r = gnu_vector_type(declaration, m.vector_bytes, type);
        if (r != analysis_result::well_formed)
            return r;
    }
    if (m.ext_vector.given() || s.ext_vector.given()) {
        /* [ext:clang_ext_vector_type] only a typedef-name's */
        if (!s.typedef_ || m.qualifier || m.qualified_namespace)
            return not_supported_because(
                declaration, "ext.clang",
                "ext_vector_type on a declaration that is no typedef");
        gnu_attributes g;
        g.ext_vector = m.ext_vector;
        if (!g.ext_vector.given())
            g.ext_vector = s.ext_vector;
        r = clang_ext_vector_type(declaration, g, type);
        if (r != analysis_result::well_formed)
            return r;
    }
    token_index section = m.section;
    if (!section)
        section = s.section;
    token_index abi_tag = m.abi_tag;
    if (!abi_tag)
        abi_tag = s.abi_tag;
    uint32_t gnu_priority = m.gnu_priority;
    if (!gnu_priority)
        gnu_priority = s.gnu_priority;
    entity_index cleanup_function = m.gnu_cleanup;
    if (!cleanup_function)
        cleanup_function = s.gnu_cleanup;
    bool is_function_type =
        type_table[type.unqualified()].kind == type_kind::function;
    uint32_t typedef_alignment = 0;
    if (s.typedef_ && !is_function_type) {
        if (s.declares_class && aligned)
            lower_unnamed_class_alignment(type, aligned);
        VTRY_VALUE(t, typedef_declarator(declaration, m.id, type, s, aligned));
        typedef_alignment = t.alignment;
        aligned = 0;
    }
    /* [ext:gnu_attributes] an object of a typedef-name's type declared
       with aligned */
    uint32_t object_alignment = 0;
    if (!s.typedef_ && !is_function_type)
        object_alignment = typedef_alignment_of(s, type);
    if (!is_function_type) {
        VTRY(checked, array_element_alignment(declaration, type,
                                              typedef_alignment_of(s, type)));
    }
    /* (a member defined outside its class may repeat the declaration's
       abi_tag and visibility: checked against the member below; and
       exclude_from_explicit_instantiation and noinline, which only mark
       the member) */
    GnuFlags others = gnu_flags.without(
        GnuFlag::abi_tag | gnu_visibility_flags | GnuFlag::always_inline |
        GnuFlag::exclude_from_explicit_instantiation | GnuFlag::noinline |
        GnuFlag::preserve_most | GnuFlag::preserve_all |
        /* [dcl.attr.noreturn]/1: repeated from the member's first
           declaration */
        GnuFlag::noreturn);
    /* (a static data member defined outside its class takes its section
       and used there) */
    GnuFlags qualified_others = others;
    if (!is_function_type && !s.typedef_ && m.qualifier)
        qualified_others -= GnuFlag::section | GnuFlag::used |
                            GnuFlag::require_constant_initialization;
    /* (noreturn repeated on a member function's definition:
       partition_alloc's [[noreturn]] void C::f()) */
    if (is_function_type && m.qualifier)
        qualified_others -= GnuFlag::noreturn;
    /* [dcl.align]/6: the defining declaration of a variable may have an
       alignment its other declarations have not (partition_alloc's static
       member); [ext:gnu_attributes] visibility on the definition of a
       namespace's variable (boringssl's OPENSSL_ia32cap_P) */
    bool defines_variable = !is_function_type && !s.typedef_;
    /* (weak on a namespace's or a class's member function definition:
       abseil's ABSL_ATTRIBUTE_WEAK StatusBuilder& StatusBuilder::SetCode) */
    if (is_function_type && (m.qualified_namespace || m.qualifier))
        qualified_others -= GnuFlag::weak;
    GnuFlags qualified_ns_allowed;
    if (defines_variable)
        qualified_ns_allowed = gnu_visibility_flags;
    else if (is_function_type)
        /* (noreturn repeated on the definition of a namespace's function:
           llvm-objdump's [[noreturn]] void objdump::reportError,
           [dcl.attr.noreturn]/1) */
        qualified_ns_allowed = gnu_visibility_flags | GnuFlag::noinline |
                               GnuFlag::always_inline | GnuFlag::weak |
                               GnuFlag::noreturn;
    if ((aligned && (s.typedef_ || is_function_type)) ||
        ((qualified_others || (aligned && !defines_variable)) &&
         (m.qualifier || m.qualified_namespace)) ||
        (m.qualified_namespace && gnu_flags.without(qualified_ns_allowed)))
        return not_supported_because(
            declaration, "ext.gnu",
            "a GNU attribute on this typedef, function or qualified name");
    /* [basic.lookup.qual]/3: "names following the qualified-id are looked up in
       the scope of the member's class or namespace": the initializer of a
       static data member, or of a namespace's variable, defined by a qualified
       name is analysed there */
    struct scope_restore {
        entity_index &scope;
        entity_index saved;
        ~scope_restore()
        {
            scope = saved;
        }
    } restore = {current_scope, current_scope};
    entity_index declared_in_scope = current_scope;
    if (m.qualifier && instantiating &&
        type_table[type.unqualified()].kind == type_kind::function) {
        /* [temp.mem]/1: the definition outside the class of a member
           function template's specialization declares the specialization
           (instantiate_definition) */
        entity_index declared = 0;
        VTRY(r3, declare_specialization(declaration, m.id, type, s,
                                        m.exceptions, declared));
        last_declared = declared;
        return r3;
    }
    if (m.qualifier &&
        type_table[type.unqualified()].kind == type_kind::function) {
        if (initialized)
            return not_supported_because(
                declaration, "dcl.init",
                "an initializer on a member function's redeclaration");
        analysis_result redeclared = member_redeclaration(
            declaration, m.id, m.qualifier, type, s, m.exceptions, definition);
        /* [ext:gnu_attributes] the definition's inlining hints are the
           member's (V8's ALWAYS_INLINE) */
        if (redeclared == analysis_result::well_formed && last_declared)
            entity_table[last_declared].gnu_flags |=
                gnu_flags & (GnuFlag::noinline | GnuFlag::always_inline |
                             GnuFlag::preserve_most | GnuFlag::preserve_all |
                             GnuFlag::weak);
        if (redeclared != analysis_result::well_formed ||
            !added_member_defaults || !last_declared)
            return redeclared;
        /* (/6: added to the class's set, analysed as its own in the class's
           scope) */
        entity_index defined = last_declared;
        scoped_value keep_declared(last_declared);
        scoped_value<entity_index> in_class(current_scope, m.qualifier);
        scoped_value<bool> as_member(analysing_member_defaults, true);
        analysis_result added =
            default_arguments(declaration, defined, entity_kind::function);
        if (added != analysis_result::well_formed)
            entity_table[defined].unknown_defaults = true;
        return added;
    }
    /* [dcl.fct]/6: "A function type with a cv-qualifier-seq or a
       ref-qualifier ... shall appear only as the function type for a
       non-static member function" (a member function template's
       specialization's is: [temp.mem]) */
    if (function_qualified() &&
        !(instantiating &&
          !is_namespace(
              entity_table[instantiations[instantiation_ref::from_number(
                                              instantiating)]
                               .template_entity]
                  .enclosing)))
        return ill_formed_at_token(m.id,
                                   "a function type with a cv-qualifier-seq "
                                   "shall appear only as the function type "
                                   "for a non-static member function",
                                   "dcl.fct");
    /* [stmt.pre]/4: "The declarator shall not specify a function or an
       array." */
    if (in_condition &&
        (type_table[type.unqualified()].kind == type_kind::function ||
         type_table[type.unqualified()].kind == type_kind::array))
        return ill_formed_at_token(m.id,
                                   "the declarator of a condition shall not "
                                   "specify a function or an array",
                                   "stmt.pre");
    entity_kind kind = entity_kind::variable;
    if (s.typedef_)
        kind = entity_kind::typedef_name;
    else if (type_table[type.unqualified()].kind == type_kind::function)
        kind = entity_kind::function;
    bool placeholder = contains_placeholder(type);
    if (placeholder && kind == entity_kind::variable && initialized) {
        VTRY(pr, redeclared_placeholder_variable(declaration, m, init, type,
                                                 placeholder));
    }
    if (placeholder || kind == entity_kind::function) {
        VTRY_SET(r, placeholder_declaration(declaration, m, type, kind,
                                            placeholder, initialized));
    }
    /* [ext:gnu_attributes] noreturn on what is no function (a pointer to
       function, a typedef-name): GCC and clang make it part of the
       function type pointed to */
    if (m.noreturn_suffix && kind != entity_kind::function)
        return ill_formed_at_token(m.noreturn_suffix,
                                   "noreturn applies to a function only",
                                   "dcl.attr.noreturn");
    if (gnu_flags.has(GnuFlag::noreturn) && kind != entity_kind::function)
        return not_supported_because(declaration, "ext.gnu",
                                     "noreturn on something not a function");
    /* [ext:gnu_attributes] require_constant_initialization: on a variable
       with static or thread storage duration (clang: "only applies to
       global variables"), the declarator's own definition or a static data
       member's (LLVM's options structs' Default) */
    bool require_constant_initialization =
        gnu_flags.has(GnuFlag::require_constant_initialization);
    if (require_constant_initialization &&
        (kind != entity_kind::variable || m.qualified_namespace ||
         !(is_namespace(current_scope) || function_state.active) ||
         (at_block_scope() && !s.static_ && !s.extern_ && !s.c11_thread_local)))
        return not_supported_because(
            declaration, "ext.gnu",
            "require_constant_initialization on this declaration");
    /* [dcl.constinit]/1: "The constinit specifier shall be applied only
       to a declaration of a variable with static or thread storage
       duration." */
    if (s.constinit_ &&
        (kind != entity_kind::variable ||
         (at_block_scope() && !s.static_ && !s.extern_ && !s.c11_thread_local)))
        return ill_formed(declaration,
                          "the constinit specifier shall be applied only to "
                          "a declaration of a variable with static or "
                          "thread storage duration",
                          "dcl.constinit");
    /* [dcl.constexpr]/2: consteval only on a function */
    if (s.consteval_ && kind != entity_kind::function)
        return ill_formed(declaration,
                          "the consteval specifier shall be applied only to "
                          "the declaration of a function or function "
                          "template",
                          "dcl.constexpr");
    /* [depr.static.constexpr]/1: the member, inline and initialized in its
       class, redeclared without an initializer outside it (in a template's
       member definition too) is not initialized again */
    bool redundant =
        m.qualifier && !initialized && !variable_instantiating &&
        tokens.files.behavior.edition >= standard_edition::cplusplus_17 &&
        constexpr_member_redeclaration(m);
    /* (a definition whose member has its initializer from the class) */
    bool initialized_in_class =
        !initialized &&
        (constexpr_member_redeclaration(m) || member_initialized_in_class(m));
    if (redundant && s.constexpr_)
        type = add_cv(type, cv_const);
    if (s.constexpr_ && kind == entity_kind::variable && !redundant) {
        /* [dcl.constexpr]/10: "A constexpr specifier used in an object
           declaration declares the object as const.  Such an object shall
           have literal type and shall be initialized." */
        qualified_type element = type;
        while (type_table[element.unqualified()].kind == type_kind::array)
            element = type_table[element.unqualified()].operand;
        const struct type record = type_table[element.unqualified()];
        if (record.kind == type_kind::class_type &&
            literal_type(element) == constness::not_constant)
            return ill_formed_at_token(m.id,
                                       "a constexpr object shall have "
                                       "literal type",
                                       "dcl.constexpr");
        if (record.kind == type_kind::none)
            return not_supported_because(declaration, "basic.types",
                                         "an object whose type is unknown");
        /* an object of class type default-initialized: its default
           constructor ([dcl.init]/7.1), which the evaluator does not run
           here yet, except a trivial one of a class without non-static
           data members, which leaves nothing to evaluate
           ([dcl.init]/7.1) */
        /* [depr.static.constexpr]/1: a member's redundant redeclaration
           initializes nothing, whatever its type */
        bool undefined = !initialized && !initialized_in_class;
        if (undefined && record.kind == type_kind::class_type) {
            const entity &c = entity_table[record.entity];
            /* a class with a default constructor that does something is
               default-initialized below, and its evaluation must be a
               constant ([dcl.constexpr]/10) */
            bool by_constructor =
                c.details().first_constructor &&
                !trivial_defaulted_default_constructor(record.entity);
            /* [dcl.constexpr]/10: "In any constexpr variable declaration,
               the full-expression of the initialization shall be a
               constant expression": the default-initialization of a class
               with no user-provided constructor leaves a member without a
               default member initializer indeterminate
               ([dcl.init]/7.2, [expr.const]/5.8), so none is
               const-default-constructible ([dcl.init]/7) */
            if (!by_constructor && !c.details().dynamic &&
                !c.details().first_constructor && c.member_count &&
                !const_default_constructible(record.entity))
                return ill_formed_at_token(m.id,
                                           "a constexpr object shall be "
                                           "initialized: its default "
                                           "initialization leaves a member "
                                           "indeterminate",
                                           "dcl.constexpr");
            if (!by_constructor &&
                (c.details().dynamic || c.member_count ||
                 (c.details().first_constructor &&
                  !trivial_defaulted_default_constructor(record.entity))))
                return not_supported_because(
                    declaration, "dcl.init",
                    "default-initialization of this class object");
        } else if (undefined)
            return ill_formed_at_token(m.id,
                                       "a constexpr object shall be "
                                       "initialized",
                                       "dcl.constexpr");
        type = add_cv(type, cv_const);
    }
    if (initialized && kind != entity_kind::variable)
        /* an initializer for a typedef-name or a function: a rule not found
           yet */
        return not_supported_because(
            declaration, "dcl.init",
            "an initializer on a typedef-name or function");
    {
        /* a reference to an array of unknown bound: [ext.clang] clang gives it
           the bound of the braced-init-list it is bound to */
        const struct type &referred = type_table[type.unqualified()];
        if (initialized &&
            (referred.kind == type_kind::lvalue_reference ||
             referred.kind == type_kind::rvalue_reference) &&
            type_table[referred.operand.unqualified()].kind ==
                type_kind::array &&
            !type_table[referred.operand.unqualified()].bound_known)
            return not_supported_because(
                declaration, "dcl.init.ref",
                "a reference to an array of unknown bound");
    }
    entity_index declared_entity = 0;
    if (redundant) {
        /* [depr.static.constexpr]/1: the member, inline and defined in its
           class, redeclared without an initializer: no second definition */
        declared_entity =
            entity_table.find(m.qualifier, tokens.identifier(m.id));
        entity_table.add_declaration(declared_entity, declaration);
        /* (a class specialization's member is instantiated where it is
           used, [temp.inst]/1; another is defined here) */
        if (!entity_table[m.qualifier].instantiation)
            weak_static_members.append(declared_entity);
        /* (lowered from here: clang defines it, internal in an unnamed
           namespace, whether it is used or not) */
        declared_name redeclared;
        redeclared.declaration = declaration;
        redeclared.outermost = current_declaration;
        redeclared.entity = declared_entity;
        redeclared.id = m.id;
        redeclared.kind = entity_kind::variable;
        redeclared.type = type;
        redeclared.claimable = declarations_claimable;
        if (!entity_table[m.qualifier].instantiation)
            declared_names.append(redeclared);
        current_scope = m.qualifier;
    } else if (m.qualifier && (instantiating || variable_instantiating)) {
        bool var_inst = variable_instantiating != 0;
        if (var_inst)
            r = declare(declaration, m.id, kind, type, s, m.exceptions,
                        definition, initialized, declared_entity);
        else
            r = declare_specialization(declaration, m.id, type, s, m.exceptions,
                                       declared_entity);
        if (r == analysis_result::well_formed && !var_inst)
            current_scope = m.qualifier;
    } else if (m.qualifier) {
        r = static_member_definition(declaration, m.id, m.qualifier, type, s,
                                     definition, declared_entity);
        if (r == analysis_result::well_formed)
            current_scope = m.qualifier;
        if (r == analysis_result::well_formed && s.constexpr_ && !s.inline_ &&
            kind == entity_kind::variable &&
            tokens.files.behavior.edition >= standard_edition::cplusplus_17)
            weak_static_members.append(declared_entity);
    } else {
        qualified_declarator = m.qualified_namespace;
        qualified_scope = m.namespace_qualifier;
        declarator_dllimport = m.gnu_flags.has(GnuFlag::dllimport);
        declarator_constinit = require_constant_initialization;
        r = declare(declaration, m.id, kind, type, s, m.exceptions, definition,
                    initialized, declared_entity);
        declarator_dllimport = false;
        declarator_constinit = false;
        qualified_declarator = false;
        if (r == analysis_result::well_formed && m.qualified_namespace)
            current_scope = entity_table[declared_entity].enclosing;
        /* (a function template specialization's definition: its default
           arguments are those instantiate gave it, [temp.inst]/12) */
        if (r == analysis_result::well_formed &&
            !(kind == entity_kind::function &&
              entity_table[declared_entity].instantiation)) {
            r = default_arguments(declaration, declared_entity, kind);
            if (r != analysis_result::well_formed &&
                kind == entity_kind::function && declared_entity)
                entity_table[declared_entity].unknown_defaults = true;
        }
        if (r == analysis_result::well_formed && m.operator_function &&
            kind == entity_kind::function) {
            entity_table[declared_entity].operator_function = true;
            entity_table[declared_entity].set(&entity_details::implemented,
                                              m.implemented);
            entity_table[declared_entity].set(&entity_details::allocation,
                                              m.allocation);
            r = operator_function_declaration(declaration, declared_entity);
        }
        if (r == analysis_result::well_formed && m.literal_operator)
            r = literal_operator_declaration(declaration, declared_entity);
    }
    last_declared = declared_entity;
    /* a read of the variable whose value stays unknown (its initializer
       evaluated to unknown, or the declaration is refused after this) is
       refused for this declaration: the evaluator names it
       (entity::holder) */
    if (r == analysis_result::well_formed && kind == entity_kind::variable &&
        declared_entity && initialized)
        entity_table[declared_entity].holder = declaration;
    if (r == analysis_result::well_formed && kind == entity_kind::variable &&
        declared_entity && initialized)
        entity_table[declared_entity].initializer_declared = true;
    if (r == analysis_result::well_formed && kind == entity_kind::variable &&
        (s.constinit_ || require_constant_initialization)) {
        /* [dcl.constinit]/1: "If the specifier is applied to any
           declaration of a variable, it shall be applied to the
           initializing declaration": one added to a later declaration is
           clang's "added after initialization" when the variable was
           defined before, not analysed */
        entity &x = entity_table[declared_entity];
        /* (a static data member initialized in its class: clang's "added
           after initialization") */
        /* (clang's attribute there is a warning, -Wrequire-constant-
           initialization's "added after initialization": the variable's
           initialization was checked without it) */
        if (m.qualifier && !initialized && !x.constinit_ && x.definition &&
            !s.constinit_)
            return analysis_result::well_formed;
        if (m.qualifier && !initialized && !x.constinit_ && x.definition)
            return ill_formed(declaration,
                              "the constinit specifier shall be applied to "
                              "the initializing declaration",
                              "dcl.constinit");
        if (s.extern_ && !initialized && x.defined && !x.constinit_)
            return not_supported_because(
                declaration, "dcl.constinit",
                "constinit added on a later declaration");
        x.constinit_ = true;
    }
    if (r == analysis_result::well_formed && placeholder &&
        kind == entity_kind::function)
        entity_table[declared_entity].placeholder_return = true;
    if (r == analysis_result::well_formed)
        set_typedef_alignment(declared_entity, typedef_alignment);
    if (r == analysis_result::well_formed && gnu_priority && !s.typedef_ &&
        !(gnu_flags & (GnuFlag::constructor | GnuFlag::destructor))) {
        /* [ext:gnu_attributes] init_priority(N): "the order of dynamic
           initialization of namespace-scope objects" (GCC, Attribute
           Syntax); on a static data member or a local variable not
           analysed */
        entity &x = entity_table[declared_entity];
        if (x.kind == entity_kind::function)
            return ill_formed(declaration,
                              "init_priority applies only to variables",
                              "ext.gnu");
        if (x.kind != entity_kind::variable || x.automatic ||
            !is_namespace(x.enclosing) || !element_class(x.type))
            /* (clang: "can only use 'init_priority' attribute on
               file-scope definitions of objects of class type") */
            return ill_formed(declaration,
                              "init_priority applies only to file-scope "
                              "definitions of objects of class type",
                              "ext.gnu");
        x.set(&entity_details::gnu_priority, gnu_priority);
    }
    if (r == analysis_result::well_formed && !s.typedef_ &&
        (aligned || gnu_flags || object_alignment)) {
        entity &x = entity_table[declared_entity];
        /* GCC: "The section attribute specifies that a function lives in
           a particular section"; on a variable of automatic storage
           duration it is an error (clang: "'section' attribute only
           applies to functions, global variables ...") */
        if (gnu_flags.has(GnuFlag::section) && x.automatic)
            return not_supported_because(
                declaration, "ext.gnu",
                "a section attribute on an automatic variable");
        if ((gnu_flags & (GnuFlag::abi_tag | GnuFlag::hidden_visibility)) &&
            (x.automatic ||
             (x.abi_tag && abi_tag && !same_abi_tag(x.abi_tag, abi_tag)) ||
             (m.qualifier && abi_tag != 0 && x.abi_tag == 0)))
            /* a local's, a second tag, or a tag the member's declaration
               lacks (clang: it must precede the definition) */
            return not_supported_because(
                declaration, "ext.gnu",
                "an abi_tag or visibility attribute on this declaration");
        /* "constructor" and "destructor" apply to a function, "cleanup" to
           a variable of automatic storage duration whose type needs no
           destruction of its own (the function runs, then C++'s
           destructor: not analysed) and whose cleanup function takes one
           parameter, a pointer */
        if ((gnu_flags & (GnuFlag::constructor | GnuFlag::destructor)) &&
            (x.kind != entity_kind::function ||
             (gnu_flags.has(GnuFlag::constructor) &&
              gnu_flags.has(GnuFlag::destructor))))
            return not_supported_because(declaration, "ext.gnu",
                                         "a constructor or destructor "
                                         "attribute not alone on a function");
        if (gnu_flags.has(GnuFlag::cleanup)) {
            entity_index k = element_class(x.type);
            if (x.kind != entity_kind::variable || !x.automatic ||
                (k && !trivial_class(k)) ||
                !gnu_cleanup_takes_pointer(cleanup_function))
                return not_supported_because(
                    declaration, "ext.gnu",
                    "a cleanup attribute on this variable or function");
            x.set(&entity_details::gnu_cleanup, cleanup_function);
        }
        x.gnu_flags |= gnu_flags;
        uint32_t enable_if = enable_if_joined(s.enable_if, m.enable_if);
        if (enable_if)
            x.set(&entity_details::enable_if, enable_if);
        if (gnu_flags & (GnuFlag::constructor | GnuFlag::destructor))
            x.set(&entity_details::gnu_priority, gnu_priority);
        if (section)
            x.set(&entity_details::section, section);
        if (abi_tag)
            x.abi_tag = abi_tag;
        if (aligned > x.details().alignment)
            x.set(&entity_details::alignment, static_cast<uint32_t>(aligned));
        if (object_alignment > x.details().alignment)
            x.set(&entity_details::alignment, object_alignment);
        if (gnu_flags.has(GnuFlag::diagnose_if))
            diagnose_if_declared(declaration, declared_entity);
    }
    /* [ext:clang_c11_thread_local] _Thread_local: a variable of thread
       storage duration; clang: "'_Thread_local' variables must have global
       storage" (at block scope, static too) */
    if (r == analysis_result::well_formed && s.c11_thread_local) {
        entity &x = entity_table[declared_entity];
        if (x.kind != entity_kind::variable)
            return ill_formed(declaration,
                              "_Thread_local applies only to a variable",
                              "ext.clang");
        if (!s.cxx_thread_local && !s.static_ && !s.extern_ && !m.qualifier &&
            at_block_scope())
            return ill_formed(declaration,
                              "a _Thread_local variable at block scope is "
                              "declared static",
                              "ext.clang");
        /* [dcl.constexpr]/3.5.3: no definition of a variable of static or
           thread storage duration in a constexpr function's body (before
           C++23): clang's "never produces a constant expression" is not
           analysed */
        if (s.cxx_thread_local && function_state.active &&
            function_state.function &&
            entity_table[function_state.function].constexpr_)
            return not_supported_because(
                declaration, "dcl.constexpr",
                "thread_local in a constexpr function");
        /* (an earlier declaration without it) */
        if (!x.c11_thread_local && !specialization_declares_member &&
            !variable_instantiating &&
            (m.qualifier || x.first_declaration != x.last_declaration))
            return thread_local_mismatch(declaration);
        x.c11_thread_local = true;
        x.cxx_thread_local |= s.cxx_thread_local;
    }
    if (r == analysis_result::well_formed && !s.c11_thread_local &&
        kind == entity_kind::variable && declared_entity &&
        entity_table[declared_entity].c11_thread_local &&
        !specialization_declares_member && !variable_instantiating)
        return thread_local_mismatch(declaration);
    /* [dcl.stc]: register only on a variable of block scope.
       [ext:gnu_asm_labels] GNU's register variables, which name a machine
       register, have no rules */
    if (r == analysis_result::well_formed && s.register_) {
        if (m.asm_label)
            return not_supported_because(declaration, "ext.gnu",
                                         "a register variable in a register");
        if (!at_block_scope() ||
            entity_table[declared_entity].kind != entity_kind::variable)
            return ill_formed(declaration,
                              "register applies only to variables of block "
                              "scope and function parameters",
                              "dcl.stc");
    }
    /* [ext:gnu_asm_labels] the symbol of a function or variable with
       static storage duration; a later declaration may leave it out, a
       different one is clang's error */
    if (r == analysis_result::well_formed && m.asm_label) {
        entity &x = entity_table[declared_entity];
        if (s.typedef_ || x.automatic || m.qualifier || m.qualified_namespace ||
            (x.kind != entity_kind::function &&
             x.kind != entity_kind::variable))
            return not_supported_because(declaration, "ext.gnu",
                                         "an asm label on this declaration");
        if (x.details().asm_label &&
            !same_token_spelling(x.details().asm_label, m.asm_label))
            return not_supported_because(
                declaration, "ext.gnu",
                "a redeclaration with a different asm label");
        x.set(&entity_details::asm_label, m.asm_label);
    }
    /* [dcl.array]/8: the bound of an earlier declaration (declare took it)
       is the one the initializer fills */
    if (r == analysis_result::well_formed && kind == entity_kind::variable &&
        type_table[type.unqualified()].kind == type_kind::array &&
        !type_table[type.unqualified()].bound_known) {
        qualified_type known = entity_table[declared_entity].type;
        const struct type &k = type_table[known.unqualified()];
        if (k.kind == type_kind::array && k.bound_known)
            type = known;
    }
    /* [dcl.link]/1: "All functions and variables whose names have external
       linkage ... have a language linkage"; /5: the linkage-specification's
       ([dcl.link]/6: a later declaration without one keeps it) */
    if (r == analysis_result::well_formed && c_language && !at_block_scope() &&
        (kind == entity_kind::function || kind == entity_kind::variable) &&
        !(kind == entity_kind::function &&
          s.gnu_flags.has(GnuFlag::overloadable)) &&
        entity_table[declared_entity].linkage_of_name != linkage::internal)
        entity_table.give_c_linkage(declared_entity);
    if (r == analysis_result::well_formed && kind == entity_kind::variable &&
        entity_table[declared_entity].defined)
        require_destructor_definition(type);
    /* [ext:clang_vla] a variable length array is an automatic variable's */
    if (r == analysis_result::well_formed && kind == entity_kind::variable &&
        variable_length_array(type) && !entity_table[declared_entity].automatic)
        return not_supported_because(
            declaration, "dcl.array",
            "a variable length array that is not automatic");
    /* the declaration statement's variables (statement) */
    if (r == analysis_result::well_formed && function_state.active &&
        kind == entity_kind::variable && declared_in_scope == current_scope &&
        !is_namespace(entity_table[declared_entity].enclosing))
        block_variables.append(declared_entity);
    /* [class.dtor]/16, [dcl.fct.def.delete]/2: "the destructor is
       potentially invoked" for an object defined here: a deleted one is
       ill-formed (as clang) [impl.clang] */
    if (r == analysis_result::well_formed && kind == entity_kind::variable &&
        entity_table[declared_entity].defined && !s.extern_ &&
        !entity_table[declared_entity].nonstatic_member) {
        entity_index record = element_class(element_type(type));
        if (is_class_entity(record) && destructor_deleted(record))
            return ill_formed(declaration,
                              "a program that refers to a deleted function "
                              "implicitly or explicitly is ill-formed: the "
                              "destructor of the object is deleted",
                              "class.dtor");
        /* [class.access]/1: a private or protected one is named from
           here, by the declaration's context */
        if (is_class_entity(record) &&
            entity_table[record].details().destructor &&
            !accessible(entity_table[record].details().destructor))
            return ill_formed(declaration,
                              "the destructor of the object is potentially "
                              "invoked and it is private or protected",
                              "class.access");
    }
    bool default_constructed = false;
    if (r == analysis_result::well_formed && !initialized &&
        !initialized_in_class && kind == entity_kind::variable &&
        entity_table[declared_entity].defined && !s.extern_) {
        VTRY(r2,
             default_initialize_variable(declaration, declared_entity, type,
                                         s.constexpr_, default_constructed));
    }
    if (r == analysis_result::well_formed && !initialized &&
        entity_table[declared_entity].automatic && function_state.active &&
        !tokens.files.behavior.has(language_feature::rvalue_references)) {
        /* C++03's [stmt.dcl]/3: "unless the variable has POD type and is
           declared without an initializer": a class's POD-ness before
           C++11 is not analysed */
        entity_index k = element_class(entity_table[declared_entity].type);
        if (is_class_entity(k) && !assigned_bitwise(k))
            return not_supported_because(
                declaration, "stmt.dcl",
                "a jump-relevant class variable before C++11");
    }
    /* [ext:gnu_labels_as_values] a computed goto shall not leave the scope
       of a variable with a non-trivial destructor (clang's "jump exits
       scope of variable with non-trivial destructor") */
    if (r == analysis_result::well_formed && function_state.active &&
        entity_table[declared_entity].automatic && default_constructed &&
        !tokens.files.behavior.microsoft_extensions &&
        !tokens.files.behavior.microsoft_compatibility) {
        /* [stmt.dcl]/3: a non-vacuous initialization is a declaration with
           initialization (Microsoft's modes make the jump past one a
           warning, which analysis does not tell apart) */
        jump_point point;
        point.scope = current_scope;
        point.at = m.id;
        function_state.initialized.append(point);
    }
    /* [ext:clang_vla] clang: "jump bypasses initialization of variable
       length array", initialized or not */
    if (r == analysis_result::well_formed && variable_length_array(type) &&
        entity_table[declared_entity].automatic && function_state.active) {
        jump_point point;
        point.scope = current_scope;
        point.at = m.id;
        function_state.initialized.append(point);
    }
    if (r == analysis_result::well_formed && function_state.active &&
        entity_table[declared_entity].automatic) {
        entity_index k = element_class(entity_table[declared_entity].type);
        if (is_class_entity(k) && entity_table[k].details().destructor) {
            jump_point point;
            point.scope = current_scope;
            point.at = m.id;
            function_state.destroyed.append(point);
        }
    }
    if (r != analysis_result::well_formed || !initialized)
        return r;
    /* [stmt.dcl]/3: a local variable with automatic storage duration and an
       initializer, which a jump shall not bypass */
    if (entity_table[declared_entity].automatic && function_state.active) {
        jump_point point;
        point.scope = current_scope;
        point.at = m.id;
        function_state.initialized.append(point);
    }
    /* until the initializer is analysed (and if it is unsupported) the
       value of a variable that may be usable in constant expressions is
       unknown */
    {
        Qualifiers cv = cv_of(type_table, type);
        if (s.constexpr_ ||
            (cv.has(cv_const) && !cv.has(cv_volatile) && is_integral(type)))
            entity_table[declared_entity].usable = constness::unknown;
    }
    initialized_value value;
    value.evaluation = constness::unknown;
    value.value = 0;
    qualified_type before = type;
    {
        const struct type t = type_table[type.unqualified()];
        entity_table[declared_entity].bound_unknown =
            t.kind == type_kind::array && !t.bound_known;
    }
    uint32_t calls_before = constexpr_calls;
    /* [dcl.constexpr]/10: a constexpr variable of scalar type at namespace
       or class scope is initialized by a constant expression, its value
       folded below (or the declaration is ill-formed): its temporaries live
       only in the constant evaluation, as a static_assert's */
    unsigned constant_scalar = 0;
    if (s.constexpr_ && !entity_table[declared_entity].automatic &&
        !function_state.active &&
        (is_arithmetic(type) ||
         type_table[type.unqualified()].kind == type_kind::enumeration))
        constant_scalar = 1;
    scoped_value<unsigned> constant_initializer(
        constant_only, constant_only + constant_scalar);
    unsigned temporaries_before = constant_only_temporaries;
    if (supplied) {
        /* an initializer analysis made, "= E" ([stmt.ranged]/1) */
        expression_meaning given = supplied.value();
        scoped_value<entity_index> deducing(deducing_variable, declared_entity);
        if (placeholder)
            r = deduced_initialization(declaration, given, false,
                                       InitForm::copy, declared_entity, type,
                                       value);
        else
            r = initialize_with(declaration, given, type, InitForm::copy)
                    .into(value);
    } else if (placeholder) {
        scoped_value<entity_index> deducing(deducing_variable, declared_entity);
        r = deduced_initializer(init, declared_entity, type, value);
    } else {
        /* (a constexpr reference to a static temporary: the evaluator has
           no rule for it) */
        declared_initializer = !s.constexpr_;
        r = initializer(init, type, value);
        declared_initializer = false;
    }
    if (r != analysis_result::well_formed)
        return r;
    entity_table[declared_entity].bound_unknown = false;
    if (!(before == type)) {
        /* [dcl.array]/7: an array of unknown bound completed by its
           initializer, whether or not what follows is analysed */
        entity_table[declared_entity].type = type;
        declared_names.back().type = type;
    }
    /* [stmt.ranged]/1: "= *begin" reads the variable begin, which is not
       usable in constant expressions ([expr.const]) */
    if (supplied && !s.constexpr_)
        value.evaluation = constness::not_constant;
    /* [expr.const]/5.16 allows the modification of an object "whose
       lifetime began within the evaluation of E" (a temporary bound to a
       member of the object being initialized), which the analysis takes
       for one that is not a constant expression: the evaluator decides
       for an object of class type */
    if (s.constexpr_ && value.node &&
        value.evaluation == constness::not_constant) {
        qualified_type element = type;
        while (type_table[element.unqualified()].kind == type_kind::array)
            element = type_table[element.unqualified()].operand;
        if (type_table[element.unqualified()].kind == type_kind::class_type)
            value.evaluation = constness::unknown;
    }
    /* [basic.start.static]/2: "Constant initialization is performed if a
       variable or temporary object with static or thread storage duration
       is constant-initialized": whether an initializer that invokes a
       constexpr function is one is the evaluator's; its value becomes the
       initializer, which lowering emits as data */
    if (s.constexpr_ && value.evaluation == constness::unknown &&
        (type_table[type.unqualified()].kind == type_kind::lvalue_reference ||
         type_table[type.unqualified()].kind == type_kind::rvalue_reference) &&
        value.node)
        value.evaluation = evaluate_reference_binding(value.node);
    /* [expr.const]/3: a const integral local may be usable in constant
       expressions, which decides whether a lambda that names it captures
       it: evaluated, not refused if the evaluator cannot tell (it is then
       unknown, as before) */
    if (entity_table[declared_entity].automatic && !s.constexpr_ &&
        value.node && value.evaluation == constness::unknown &&
        entity_table[declared_entity].usable == constness::unknown) {
        constant_value v;
        constness c = evaluate_value(value.node, v);
        if (c == constness::not_constant) {
            value.evaluation = c;
        } else if (c == constness::constant) {
            expression_meaning folded;
            folded.type = semantics[value.node].type;
            folded.category = value_category::prvalue;
            evaluated_meaning(folded, v);
            value.node = expression_node(semantic_kind::constant, folded,
                                         semantics[value.node].at);
            value.evaluation = constness::constant;
            value.value = folded.value;
        }
    }
    /* [dcl.constinit]/2: a constinit variable's initialization is checked
       as a constexpr variable's is */
    bool constinit_here = s.constinit_ || declarator_constinit ||
                          entity_table[declared_entity].constinit_;
    /* [ext:gnu_vector_size] (a vector's list, cast or operator is analysed
       as not constant: the evaluator says) */
    bool vector_constexpr =
        s.constexpr_ && is_vector_kind(type_table[type.unqualified()].kind) &&
        value.evaluation == constness::not_constant;
    if (((s.constexpr_ || constinit_here ||
          (!entity_table[declared_entity].automatic &&
           constexpr_calls != calls_before)) &&
         value.evaluation == constness::unknown) ||
        vector_constexpr) {
        /* an initializer with no tree (a list of a class's members, ...)
           the evaluator cannot run */
        qualified_type element = type;
        while (type_table[element.unqualified()].kind == type_kind::array)
            element = type_table[element.unqualified()].operand;
        /* (an array: the evaluator runs its initialization element by
           element, whatever the element type) */
        bool of_class =
            type_table[element.unqualified()].kind == type_kind::class_type ||
            type_table[element.unqualified()].kind == type_kind::pointer ||
            type_table[element.unqualified()].kind ==
                type_kind::pointer_to_member ||
            !(element == type);
        if (!value.node) {
            if (s.constexpr_)
                return not_supported_because(
                    declaration, expr_const_reason(),
                    "a constexpr variable with no initializer value");
        } else if (of_class ||
                   is_vector_kind(type_table[type.unqualified()].kind) ||
                   type_table[type.unqualified()].kind == type_kind::complex) {
            /* an object of class type: the evaluator checks that its
               initialization is a constant expression, and lowering
               initializes it as written (a variable that is not constexpr
               is initialized dynamically, which gives the same value) */
            /* (a constinit variable of a class with no user-provided
               constructor in the initialization: a list, a value
               initialization or a defaulted default constructor; the
               evaluator is not asked of a constexpr constructor's
               uninitialized subobjects or union members, [dcl.constinit]/2) */
            bool defaulted_construction =
                semantics[value.node].kind == semantic_kind::zero ||
                semantics[value.node].kind == semantic_kind::initializer_list ||
                (semantics[value.node].kind == semantic_kind::construct &&
                 entity_table[semantics[value.node].entity_b()].special ==
                     special_member::constructor &&
                 entity_table[type_table[element.unqualified()].entity]
                     .defaulted_default_constructor);
            /* (a constructor of the class's own: asked, but only a
               constant answer is taken, as the constexpr constructor may
               leave subobjects uninitialized, which constinit allows,
               [dcl.constinit]/2, [dcl.constexpr]/4) */
            bool own_construction =
                !defaulted_construction && !s.constexpr_ && constinit_here &&
                semantics[value.node].kind == semantic_kind::construct;
            /* (or an address constant: a pointer to a function, an object
               or a string literal, [expr.const]/13) */
            bool address_constant =
                type_table[type.unqualified()].kind == type_kind::pointer ||
                type_table[type.unqualified()].kind ==
                    type_kind::pointer_to_member;
            if (own_construction) {
                uint32_t data = 0;
                /* (data: the value as a tree, which lowering emits; none,
                   and the initialization stays dynamic, unproved) */
                if (evaluate_variable(type, value.node,
                                      semantics[value.node].at, data,
                                      declared_entity) == constness::constant &&
                    data) {
                    value.evaluation = constness::constant;
                    value.node = data;
                }
            } else if (s.constexpr_ ||
                       (constinit_here &&
                        (defaulted_construction || address_constant))) {
                uint32_t data = 0;
                constness c = evaluate_variable(type, value.node,
                                                semantics[value.node].at, data,
                                                declared_entity);
                if (vector_constexpr) {
                    /* what the evaluator does not follow is left to the
                       check below */
                    if (c != constness::constant || !data)
                        c = constness::not_constant;
                    else
                        value.evaluation = constness::constant;
                }
                if (c == constness::constant && !s.constexpr_)
                    value.evaluation = constness::constant;
                if (c == constness::unknown) {
                    analysis_result refused =
                        not_supported(declaration, expr_const_reason());
                    evaluator_stop_detail();
                    return refused;
                }
                if (c == constness::not_constant)
                    value.evaluation = constness::not_constant;
                /* [basic.start.static]/2: constant initialization, its
                   value as data */
                if (data)
                    value.node = data;
            }
        } else if (s.constexpr_ &&
                   keep_wide_value(declared_entity, value.node)) {
            /* (a 128-bit value: the evaluator's, the initializer as
               written) */
        } else if (!s.constexpr_ && !constinit_here &&
                   (type_table[type.unqualified()].kind ==
                        type_kind::lvalue_reference ||
                    type_table[type.unqualified()].kind ==
                        type_kind::rvalue_reference)) {
            /* [expr.const]/13: a reference bound to the result of a
               constexpr call that names an object of static storage
               duration is initialized statically, as data */
            uint32_t data = 0;
            constness c =
                evaluate_variable(type, value.node, semantics[value.node].at,
                                  data, declared_entity);
            if (c == constness::constant && data) {
                value.evaluation = c;
                value.node = data;
            }
        } else {
            constant_value v;
            bool constant = false;
            VTRY_SET(r,
                     evaluate_constant(declaration, value.node, v, constant));
            if (constant) {
                expression_meaning folded;
                folded.type = semantics[value.node].type;
                folded.category = value_category::prvalue;
                evaluated_meaning(folded, v);
                value.node = expression_node(semantic_kind::constant, folded,
                                             semantics[value.node].at);
                value.evaluation = constness::constant;
                value.value = folded.value;
            } else if (s.constexpr_) {
                value.evaluation = constness::not_constant;
            }
        }
    }
    if (!s.constexpr_ && !constinit_here)
        constant_construction(declared_entity, type, value);
    /* (a value not folded, a 128-bit one, is lowered as written, with the
       temporaries constant_only let through; one the evaluator calls not
       constant may be an error of ours) */
    if (constant_only_temporaries != temporaries_before && value.node &&
        semantics[value.node].kind != semantic_kind::constant)
        return not_supported_because(
            declaration, "class.temporary",
            "a constexpr initializer with temporaries that is not folded");
    const struct type record = type_table[type.unqualified()];
    /* [basic.def]/5: "In the definition of an object, the type of that
       object shall not be an incomplete type" */
    if (record.kind == type_kind::array && !record.bound_known)
        return ill_formed_at_token(m.id,
                                   "in the definition of an object, the type "
                                   "of that object shall not be an "
                                   "incomplete type",
                                   "basic.def");
    if (entity_table[declared_entity].constinit_) {
        VTRY(made, constant_initialized(declaration, type, value));
    }
    entity &e = entity_table[declared_entity];
    e.definition = value.node;
    if (!function_state.active) {
        definition_record d2;
        d2.declaration = current_declaration;
        d2.entity = declared_entity;
        definitions.append(d2);
    }
    /* [dcl.constexpr]/10: "In any constexpr variable declaration, the
       full-expression of the initialization shall be a constant
       expression" */
    /* [basic.start.static]/2: constant initialization, the value as data */
    initialized_value lanes_value;
    if (s.constexpr_ && value.evaluation == constness::not_constant &&
        splat_call_value(declaration, value.node, type, lanes_value)) {
        value.node = lanes_value.node;
        value.evaluation = constness::constant;
        entity_table[declared_entity].definition = value.node;
    }
    if (s.constexpr_ && value.evaluation == constness::not_constant) {
        /* [ext:gnu_vector_size] a vector computed by a function or by lane
           operators: the evaluator has no rules for it, so whether it is a
           constant is not known */
        qualified_type lanes = type;
        while (type_table[lanes.unqualified()].kind == type_kind::array)
            lanes = type_table[lanes.unqualified()].operand;
        if (is_vector_kind(type_table[lanes.unqualified()].kind))
            return not_supported_because(declaration, "expr.const",
                                         "a computed constexpr vector");
    }
    if (s.constexpr_) {
        if (value.evaluation == constness::not_constant) {
            entity_table[declared_entity].usable = constness::not_constant;
            /* (only when the evaluator applies a rule of [expr.const]/5
               to it: a not constant the analysis folded without one may
               be an error of ours) */
            if (value.node && refuted_by_rule(value.node))
                entity_table[declared_entity].unusable_initializer = true;
        }
        if (value.evaluation == constness::not_constant)
            return ill_formed_at_token(m.id,
                                       "in any constexpr variable "
                                       "declaration, the full-expression of "
                                       "the initialization shall be a "
                                       "constant expression",
                                       "dcl.constexpr");
    }
    /* [expr.const]/3: "A variable is usable in constant expressions after
       its initializing declaration is encountered if it is a constexpr
       variable, or it is a constant-initialized variable of
       const-qualified integral or enumeration type." */
    Qualifiers cv = cv_of(type_table, type);
    bool integral_const =
        cv.has(cv_const) && !cv.has(cv_volatile) &&
        ((record.kind == type_kind::fundamental && is_integral(type)) ||
         record.kind == type_kind::enumeration);
    e.usable = constness::not_constant;
    /* [impl.clang] a weak variable's initializer "is not considered
       constant because it may be different at runtime" ([ext:gnu_attributes]
       weak): not usable in constant expressions */
    if (e.gnu_flags.has(GnuFlag::weak))
        integral_const = false;
    if (s.constexpr_ || integral_const) {
        e.usable = value.evaluation;
        e.value = value.value;
        e.constexpr_ = s.constexpr_;
    }
    /* [expr.const]/3: a variable of reference type is potentially-constant
       too; bound to a variable of static storage duration, its
       initialization is a constant expression ([expr.const]/11: that
       object's address is a permitted result) */
    if ((record.kind == type_kind::lvalue_reference ||
         record.kind == type_kind::rvalue_reference) &&
        !e.gnu_flags.has(GnuFlag::weak)) {
        uint32_t bound = value.node;
        if (bound && semantics[bound].kind == semantic_kind::bind_reference)
            bound = semantics[bound].a;
        if (bound && semantics[bound].kind == semantic_kind::entity) {
            entity_index referent = semantics[bound].entity_a();
            const entity &r2 = entity_table[referent];
            if (r2.kind == entity_kind::variable && !r2.automatic &&
                !r2.c11_thread_local &&
                type_table[r2.type.unqualified()].kind !=
                    type_kind::lvalue_reference &&
                type_table[r2.type.unqualified()].kind !=
                    type_kind::rvalue_reference)
                entity_table[declared_entity].set(
                    &entity_details::constant_referent, referent);
        }
    }
    return analysis_result::well_formed;
}

} // namespace cplusplus
