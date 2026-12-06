/*
 * semantic-analysis.cpp: the analysis of a translation unit, declaration
 * by declaration, and the result for what has no rules yet
 * (doc/PLAN-cxx-sema.md).
 *
 * The rules themselves are in the file of their subclause, beside the
 * grammar: a function of semantic_analysis named as the nonterminal.
 * Here is only what calls them.  A nonterminal without such a function is
 * `unsupported` with the subclause that defines it; nothing is concluded
 * about its declaration, and no diagnostic is issued.
 */
#include "../cplusplus-internal.h"
#include "frontend/cplusplus/sema.h"
#include "common/span.h"

namespace cplusplus
{

const char *analysis_result_name(analysis_result result)
{
    switch (result) {
    case analysis_result::well_formed:
        return "well-formed";
    case analysis_result::ill_formed:
        return "ill-formed";
    case analysis_result::unsupported:
        return "unsupported";
    case analysis_result::not_parsed:
        return "not-parsed";
    }
    return "";
}

semantic_analysis::semantic_analysis(const syntax_tree &tree,
                                     token_stream &tokens, const parser &p,
                                     diagnostic_consumer &diagnostics)
    : tree(tree), tokens(tokens), syntax_parser(p), diagnostics(diagnostics),
      syntax_cx(tree, tokens, p)
{
    unsupported.append(unsupported_construct());
}

analysis_result semantic_analysis::not_supported(SyntaxRef n, call_site where)
{
    return not_supported(n, syntax_kind_subclause(n.kind()), where);
}

analysis_result semantic_analysis::not_supported(SyntaxRef n,
                                                 const char *subclause,
                                                 call_site where)
{
    unsupported_construct u;
    u.node = n;
    u.subclause = subclause;
    u.file = where.file;
    u.line = where.line;
    u.function = where.function;
    u.argument_dependent = argument_named;
    /* an extension's construct is named by its source text (the first
       tokens), so the error says what it is */
    if (!strncmp(subclause, "ext.", 4) && n.index()) {
        const syntax_node &s = tree[n];
        owned_buffer text;
        size_t tokens_named = 0;
        for (token_index t = s.first_token;
             t < s.end_token && tokens_named < 16 && text.size() < 100; t++) {
            if (text.size())
                common::buffer_string_append(text.get(), " ");
            tokens.spelling(t, text.get());
            tokens_named++;
        }
        if (text.size() && tokens_named == 16)
            common::buffer_string_append(text.get(), " ...");
        if (text.size()) {
            owned_string &named = detail_texts.make(text.data(), text.size());
            u.detail = named.c_str();
        }
    }
    unsupported.append(u);
    return analysis_result::unsupported;
}

void semantic_analysis::name_lookup_detail(token_index t,
                                           const lookup_result &found)
{
    if (found.unknown &&
        found.unknown_by != entity_details::HeldCause::refused) {
        name_held_detail(t, found.unknown_by);
        last_unsupported_held_by(found.unknown_entity);
    } else if (found.unknown_entity &&
               entity_table[found.unknown_entity].template_record &&
               !entity_table[found.unknown_entity].held_by_template)
        /* [temp.dep.constexpr]/2: in a template's own declaration, only
           the parameter's bare name as an array bound is represented
           (value_parameter_named) */
        name_unsupported_detail(t, "is a non-type template parameter in an "
                                   "expression of a declarator's type");
    else if (found.unknown_entity) {
        name_unsupported_detail(t, "is declared by a declaration with no "
                                   "rules yet");
        last_unsupported_held_by(found.unknown_entity);
    } else if (found.unknown)
        name_unsupported_detail(t, "has no declaration the analysis knows: a "
                                   "scope it was searched in has names "
                                   "analysis did not follow");
    else
        name_unsupported_detail(t, "has no declaration the analysis knows: no "
                                   "scope has it");
}

/* the last refusal's name was held by a declaration that was not
   analysed for another reason than a missing rule */
void semantic_analysis::name_held_detail(token_index t,
                                         entity_details::HeldCause by)
{
    if (by == entity_details::HeldCause::ill_formed)
        name_unsupported_detail(
            t, "is declared by a declaration that is ill-formed");
    else if (by == entity_details::HeldCause::not_parsed)
        name_unsupported_detail(
            t, "is declared by a declaration that is not parsed");
}

namespace
{
/* what a template-id's name is when it is no template of the kind used
   ([temp.names]/1), for the detail of the refusal */
const char *template_name_names(const entity &e)
{
    switch (e.kind) {
    case entity::Kind::template_entity:
        return "names a template of another kind than the use needs";
    case entity::Kind::template_specialization:
        return "names a template specialization";
    case entity::Kind::class_type:
        return "names a class that is not a template";
    case entity::Kind::function:
        return "names a function";
    case entity::Kind::variable:
        return "names a variable";
    case entity::Kind::typedef_name:
        return "names a typedef-name";
    case entity::Kind::enumeration:
        return "names an enumeration";
    case entity::Kind::enumerator:
        return "names an enumerator";
    case entity::Kind::namespace_entity:
        return "names a namespace";
    case entity::Kind::pack:
        return "names a pack";
    default:
        break;
    }
    return "names something that is not a template";
}
} // namespace

/* the last refusal of a template-id whose template-name at t is no
   template the use wants: why lookup found nothing, or what it found */
void semantic_analysis::template_name_detail(token_index t,
                                             const lookup_result &found,
                                             entity_index named)
{
    if (!found.entity) {
        name_lookup_detail(t, found);
        return;
    }
    name_unsupported_detail(t, template_name_names(entity_table[named]));
}

/* the last refusal recorded names the identifier at t: "NAME what" */
void semantic_analysis::name_unsupported_detail(token_index t, const char *what)
{
    owned_buffer text;
    tokens.spelling(t, text.get());
    common::buffer_string_append(text.get(), " ");
    common::buffer_string_append(text.get(), what);
    last_unsupported_detail(text.data(), text.size());
}

analysis_result semantic_analysis::not_supported_because(SyntaxRef n,
                                                         const char *subclause,
                                                         const char *what,
                                                         call_site where)
{
    analysis_result r = not_supported(n, subclause, where);
    /* (an extension's source text, which not_supported named, stays
       behind the reason) */
    const char *source = unsupported[unsupported.size() - 1].detail;
    if (*source) {
        char text[512];
        snprintf(text, sizeof text, "%s: %s", what, source);
        last_unsupported_detail(text, strlen(text));
    } else {
        last_unsupported_detail(what, strlen(what));
    }
    return r;
}

analysis_result semantic_analysis::not_supported_caused_by(
    SyntaxRef n, const char *subclause, const char *what,
    const unsupported_construct &cause, call_site where)
{
    /* before recording, which may move what cause refers to */
    char text[1024];
    snprintf(text, sizeof text, "%s: caused by [%s] %s:%u %s", what,
             cause.subclause, cause.file, static_cast<unsigned>(cause.line),
             cause.detail);
    SyntaxRef holder = cause.holder;
    analysis_result r = not_supported(n, subclause, where);
    last_unsupported_detail(text, strlen(text));
    unsupported[unsupported.size() - 1].holder = holder;
    return r;
}

analysis_result semantic_analysis::not_supported_since(SyntaxRef n,
                                                       const char *subclause,
                                                       const char *what,
                                                       size_t refusals_before,
                                                       call_site where)
{
    if (unsupported.size() > refusals_before)
        return not_supported_caused_by(n, subclause, what,
                                       unsupported[refusals_before], where);
    return not_supported_because(n, subclause, what, where);
}

void semantic_analysis::last_unsupported_detail(const char *text, size_t size)
{
    owned_string &detail = detail_texts.make(text, size);
    unsupported[unsupported.size() - 1].detail = detail.c_str();
}

void semantic_analysis::last_unsupported_held_by(entity_index e)
{
    if (e)
        unsupported[unsupported.size() - 1].holder = entity_table[e].holder;
}

void semantic_analysis::instantiation_detail(const unsupported_construct &in)
{
    char text[512];
    snprintf(text, sizeof text, "instantiation refused: [%s] %s:%u %s",
             in.subclause, in.file, static_cast<unsigned>(in.line), in.detail);
    last_unsupported_detail(text, strlen(text));
    /* (a held name the specialization's analysis met) */
    unsupported[unsupported.size() - 1].holder = in.holder;
}

analysis_result semantic_analysis::not_supported_builtin(SyntaxRef n,
                                                         const char *subclause,
                                                         entity_index called,
                                                         const char *what,
                                                         call_site where)
{
    size_t length = 0;
    const char *spelling =
        tokens.pp.identifier_spelling(entity_table[called].name - 1, &length);
    char text[256];
    snprintf(text, sizeof text, "%.*s %s", static_cast<int>(length), spelling,
             what);
    owned_string &detail = detail_texts.make(text, strlen(text));
    analysis_result r = not_supported(n, subclause, where);
    unsupported[unsupported.size() - 1].detail = detail.c_str();
    return r;
}

analysis_result semantic_analysis::ill_formed(SyntaxRef at, const char *rule,
                                              const char *subclause)
{
    return ill_formed_at_token(at.first_token(), rule, subclause);
}

analysis_result semantic_analysis::ill_formed_at_token(token_index at,
                                                       const char *rule,
                                                       const char *subclause)
{
    diagnostics.issue(diagnostic_id::sema_violation, tokens.location(at))
        << rule << subclause;
    count_error();
    return analysis_result::ill_formed;
}

bool semantic_analysis::argument_bound_type(qualified_type t) const
{
    const struct type *x = &type_table[t.unqualified()];
    if (x->kind == type::Kind::lvalue_reference ||
        x->kind == type::Kind::rvalue_reference)
        x = &type_table[x->operand.unqualified()];
    switch (x->kind) {
    case type::Kind::pointer:
    case type::Kind::array:
    case type::Kind::function:
    case type::Kind::pointer_to_member:
        return false;
    default:
        return true;
    }
}

void semantic_analysis::count_error()
{
    if (substituting)
        return;
    if (argument_named)
        dependent_errors++;
    else
        independent_errors++;
}

analysis_result semantic_analysis::extension_used(diagnostic_id id,
                                                  token_index at,
                                                  const char *argument)
{
    diagnostic_severity severity = diagnostics.severity_now(id);
    diagnostic_message &m = diagnostics.issue(id, tokens.location(at));
    if (*argument)
        m << argument;
    if (severity == diagnostic_severity::error ||
        severity == diagnostic_severity::fatal) {
        count_error();
        return analysis_result::ill_formed;
    }
    return analysis_result::well_formed;
}

/* extension_used for an error after which clang goes on as if the rule had
   been met: a well-formed result, the declaration judged ill-formed when it
   ends (declaration()), its entities declared */
analysis_result semantic_analysis::recoverable_extension_used(diagnostic_id id,
                                                              token_index at)
{
    analysis_result r = extension_used(id, at);
    if (r == analysis_result::ill_formed) {
        record_recovered_error();
        return analysis_result::well_formed;
    }
    return r;
}

analysis_result semantic_analysis::recovered_error_at(token_index at,
                                                      const char *rule,
                                                      const char *subclause)
{
    /* the diagnostic is issued; recovery returns well_formed */
    (void)ill_formed_at_token(at, rule, subclause);
    record_recovered_error();
    return analysis_result::well_formed;
}

void semantic_analysis::record_recovered_error()
{
    if (analysing)
        analysing->recovered = true;
}

bool semantic_analysis::in_system_header(token_index at) const
{
    if (!diagnostics.files)
        return false;
    return diagnostics.files->in_system_header(tokens.location(at) +
                                               diagnostics.location_base);
}

bool semantic_analysis::in_main_file(token_index at) const
{
    if (!diagnostics.files)
        return true;
    const source_files::entry *file = diagnostics.files->find(
        tokens.location(at) + diagnostics.location_base);
    return !file || file->main;
}

bool semantic_analysis::parsed_completely(SyntaxRef n) const
{
    /* OPTIMIZATION: a tree with neither kind of node has them nowhere */
    if (!tree.count(syntax_kind::erroneous) &&
        !tree.count(syntax_kind::unparsed))
        return true;
    /* the nodes under n, without recursion: a tree is as deep as its
       source is nested */
    owned_array<SyntaxRef> work;
    work.append(n);
    while (!work.empty()) {
        SyntaxRef next = work.back();
        work.resize(work.size() - 1);
        if (next.is(syntax_kind::erroneous, syntax_kind::unparsed))
            return false;
        for (uint32_t i = 0; i < next.size(); i++) {
            SyntaxElement c = next[i];
            if (!c.is_token())
                work.append(c);
        }
    }
    return true;
}

/* whether the node is a namespace-definition ([namespace.def]) */
static bool is_namespace_definition(const syntax_tree &tree, SyntaxRef n)
{
    syntax_kind kind = tree[n].kind;
    return kind == syntax_kind::named_namespace_definition ||
           kind == syntax_kind::unnamed_namespace_definition ||
           kind == syntax_kind::nested_namespace_definition;
}

analysis_result semantic_analysis::declaration(SyntaxRef n)
{
    analysed_declaration d;
    d.node = n;
    current_declaration = n;
    size_t unsupported_before = unsupported.size();
    scoped_value refusals(declaration_refusals, unsupported_before);
    size_t held_before = held_pending.size();
    size_t scopes_before = unknown_scopes_pending.size();
    analysed_declaration *outer_analysing = analysing;
    analysing = &d;
    if (is_namespace_definition(tree, n)) {
        /* the declarations of its body are analysed as declarations of
           their own: one of them not parsed does not make the namespace
           so, and the definition has no record unless it is not
           well-formed itself */
        d.result = namespace_definition(n);
        if (d.result == analysis_result::well_formed && !d.recovered) {
            analysing = outer_analysing;
            return d.result;
        }
    } else if (tree[n].kind == syntax_kind::linkage_specification) {
        /* [dcl.link]: a linkage-specification is no scope of its own, its
           declarations are the enclosing scope's: one of them not parsed
           does not stop the others (linkage_specification() checks each) */
        d.result = linkage_specification(n);
    } else if (!parsed_completely(n)) {
        d.result = analysis_result::not_parsed;
        /* [temp.res]/6, [impl.clang]: an error clang reports in the template's
           definition makes it ill-formed, whatever the parser kept */
        if (unparsed_template_checks(n))
            d.result = analysis_result::ill_formed;
        /* what it declares is not known (a name it declares is no name
           "no scope has") */
        declaration_not_parsed_seen = true;
    } else
        d.result = declaration_by_kind(n);
    analysing = outer_analysing;
    /* a recovered error: ill-formed, what it declares declared all the
       same (hold_names does not run) */
    bool declares = d.recovered && d.result == analysis_result::well_formed;
    if (declares)
        d.result = analysis_result::ill_formed;
    bool refused_use =
        d.refused_instantiation && d.result == analysis_result::well_formed;
    if (refused_use)
        d.result = analysis_result::unsupported;
    if (d.result == analysis_result::unsupported)
        d.first_unsupported = static_cast<uint32_t>(unsupported_before);
    if (d.result == analysis_result::unsupported &&
        (tree[n].kind == syntax_kind::function_definition ||
         tree[n].kind == syntax_kind::template_declaration))
        definition_refused_seen = true;
    if (refused_use)
        d.first_unsupported = d.refused_at;
    d.has_unsupported = unsupported.size() > unsupported_before;
    /* (a linkage-specification holds the names of its own declarations) */
    /* (nor one only a specialization it required was refused in: its own
       analysis declared what it declares) */
    if (d.result != analysis_result::well_formed && !declares && !refused_use &&
        tree[n].kind != syntax_kind::linkage_specification) {
        /* [basic.scope.declarative]: a function redeclared ill-formed is
           still the function its first declaration declared */
        hold_ill_formed = d.result == analysis_result::ill_formed &&
                          !d.has_unsupported &&
                          tree[n].kind != syntax_kind::function_definition;
        hold_names(n);
        hold_ill_formed = false;
    }
    /* the names a template-declaration held while it was refused say why */
    entity_details::HeldCause cause = entity_details::HeldCause::refused;
    if (!d.has_unsupported && d.result == analysis_result::ill_formed)
        cause = entity_details::HeldCause::ill_formed;
    else if (!d.has_unsupported && d.result == analysis_result::not_parsed)
        cause = entity_details::HeldCause::not_parsed;
    for (size_t i = held_before; i < held_pending.size(); i++) {
        entity &held = entity_table[held_pending[i]];
        if (d.has_unsupported && !held.details().held_because)
            entity_table.set(held, &entity_details::held_because,
                             unsupported[unsupported_before].subclause);
        else if (!d.has_unsupported && !held.details().held_because)
            entity_table.set(held, &entity_details::held_by, cause);
        /* (a well-formed declaration that holds a name, a definition of a
           class template whose first declaration was refused, keeps the
           holder that declaration was; it is the holder when there is no
           other, a deduction guide) */
        if (d.result != analysis_result::well_formed || !held.holder)
            held.holder = n;
    }
    held_pending.resize(held_before);
    for (size_t i = scopes_before; i < unknown_scopes_pending.size(); i++) {
        entity &scope = entity_table[unknown_scopes_pending[i]];
        if (d.has_unsupported && !scope.details().unknown_because)
            entity_table.set(scope, &entity_details::unknown_because,
                             unsupported[unsupported_before].subclause);
        else if (!d.has_unsupported && !scope.details().unknown_because)
            entity_table.set(scope, &entity_details::unknown_by, cause);
    }
    unknown_scopes_pending.resize(scopes_before);
    declarations.append(d);
    return d.result;
}

analysis_result semantic_analysis::declaration_by_kind(SyntaxRef n)
{
    /* (a node the grammar does not place among declarations, (unparsed)
       or an extension's, goes to the default case) */
    return Declaration(n).visit(Overloaded{
        [&](FunctionDefinition f) {
            /* [dcl.fct]/18: an abbreviated function template */
            if (abbreviated_function(f) && !out_of_class_member(f)) {
                /* [temp.mem]/1: a member of a class that is no template
                   defined outside it (int S::m(auto) {...}) */
                if (SyntaxRef nested = out_of_class_nested(f))
                    if (entity_index c = plain_class_nominated(nested))
                        return define_plain_member_template(f, f, c);
                return function_template_definition(f, f);
            }
            /* (a declaration of the translation unit's own, not a
               template's specialization or member) */
            function_definition_postponable = true;
            return function_definition(f);
        },
        [&](TemplateDeclaration t) { return template_declaration(t); },
        [&](SimpleDeclaration d) {
            /* [dcl.fct]/22: an abbreviated function template's declaration
               (void f(auto);) */
            if (abbreviated_function(d) && !out_of_class_member(d))
                return function_template_definition(d, d);
            return simple_declaration(d);
        },
        [&](AliasDeclaration a) { return alias_declaration(a); },
        [&](StaticAssertDeclaration a) { return static_assert_declaration(a); },
        [&](EmptyDeclaration e) { return empty_declaration(e); },
        [&](AsmDeclaration a) { return asm_declaration(a); },
        [&](ExplicitSpecialization s) { return explicit_specialization(s); },
        [&](ExplicitInstantiation i) { return explicit_instantiation(i); },
        [&](DeductionGuide g) { return plain_deduction_guide(g); },
        [&](LinkageSpecification l) { return linkage_specification(l); },
        [&](NamespaceDefinition d) {
            /* in a linkage-specification */
            return namespace_definition(d);
        },
        [&](UsingDirective u) { return using_directive(u); },
        [&](NamespaceAliasDefinition a) {
            return namespace_alias_definition(a);
        },
        [&](UsingDeclaration u) {
            /* [namespace.udecl]/8: in the body of a function defined in a
               class (a friend's: LLVM's CachedHashString swap with using
               std::swap) a block-scope using-declaration, not a member's */
            if (!defining_class || !at_block_scope())
                return using_declaration(u);
            entity_index saved = defining_class;
            defining_class = entity_index();
            analysis_result r = using_declaration(u);
            defining_class = saved;
            return r;
        },
        [&](UsingEnumDeclaration u) {
            return using_enum_declaration(u, current_scope);
        },
        [&](OpaqueEnumDeclaration e) {
            type_index type = 0;
            return enum_specifier(e, type);
        },
        [&](GnuExtensionDeclaration e) {
            /* [ext:gnu_extension_keyword]: __extension__ changes no
                   meaning */
            return declaration_by_kind(e[1]);
        },
        [&](Declaration d) {
            /* [dcl.pre]/4: "An attribute-declaration has no effect" unless
               an attribute says otherwise: the ones that change nothing
               vcc generates, and those clang does not know (it ignores them,
               [dcl.attr.grammar]/6), are passed over [impl.clang] */
            SyntaxRef r = d;
            if (r.is(syntax_kind::attribute_declaration)) {
                bool ignored = true;
                for (SyntaxElement c : r.elements())
                    if (!c.is_token() && !attributes_without_effect(c))
                        ignored = false;
                if (ignored)
                    return analysis_result::well_formed;
            }
            return not_supported_because(
                d, syntax_kind_subclause(d.kind()),
                "a declaration of a kind that is not analysed");
        }});
}

void semantic_analysis::begin_translation_unit()
{
    /* [impl.clang] a typedef-name every translation unit starts with
       (the parser's names know it too) */
    {
        static const char name[] = "__builtin_va_list";
        uint32_t id = tokens.pp.identifier(name, sizeof name - 1) + 1;
        type_index va_list =
            type_table.fundamental(fundamental_type::builtin_va_list);
        if (tokens.files.behavior.va_list_is_array) {
            /* x86-64 System V: struct __va_list_tag[1] */
            qualified_type tag = qualified_type::make(
                type_table.fundamental(fundamental_type::builtin_va_list_tag),
                cv_none);
            va_list = type_table.array_of(tag, 1);
        }
        make_typedef_name(0, id, qualified_type::make(va_list, cv_none));
    }
    /* [impl.clang] __int128_t and __uint128_t, as the parser's names */
    static const struct {
        const char *name;
        fundamental_type type;
    } int128_names[] = {
        {.name = "__int128_t", .type = fundamental_type::int128},
        {.name = "__uint128_t", .type = fundamental_type::unsigned_int128}};
    for (const auto &t : int128_names) {
        uint32_t id = tokens.pp.identifier(t.name, strlen(t.name)) + 1;
        make_typedef_name(
            0, id,
            qualified_type::make(type_table.fundamental(t.type), cv_none));
    }
}

void semantic_analysis::analyse_declarations(const node_index *first,
                                             size_t count)
{
    /* each declaration records its own result (analysed_declaration) */
    for (auto &entry : common::vspan(first, count))
        (void)declaration(SyntaxRef(entry));
}

void semantic_analysis::note_late_undeclared_call(
    token_index at, uint32_t name, const owned_array<entity_index> &spaces)
{
    for (const LateUndeclaredCall &c : late_undeclared_calls)
        if (c.at == at)
            return;
    LateUndeclaredCall c;
    c.at = at;
    c.name = name;
    c.first_space = static_cast<uint32_t>(late_undeclared_spaces.size());
    c.space_count = static_cast<uint32_t>(spaces.size());
    for (entity_index s : spaces)
        late_undeclared_spaces.append(s);
    late_undeclared_calls.append(c);
}

/*
 * [temp.dep.candidate]/1, [temp.res]/8: "If every valid specialization of
 * a template ... would be ill-formed" and a dependent call's candidates:
 * the declarations argument-dependent lookup finds from the point of
 * instantiation (the end of the translation unit for what the notes
 * recorded).  A name no associated namespace declares by then is
 * undeclared: the template's definition and the declaration that
 * instantiated it are ill-formed.
 */
void semantic_analysis::check_late_undeclared_calls()
{
    for (const LateUndeclaredCall &c : late_undeclared_calls) {
        /* (a declaration kept as tokens may declare it) */
        bool in_unparsed = false;
        for (const analysed_declaration &d : declarations) {
            if (d.result != analysis_result::not_parsed)
                continue;
            for (token_index i = d.node.first_token();
                 i < d.node.end_token() && !in_unparsed; i++)
                in_unparsed = tokens[i].kind == token_kind::identifier &&
                              tokens.identifier(i) == c.name;
        }
        if (in_unparsed)
            continue;
        bool found = false;
        for (uint32_t i = 0; i < c.space_count && !found; i++)
            found = declared_in(late_undeclared_spaces[c.first_space + i],
                                c.name, lookup_filter::any) != entity_index{};
        if (found)
            continue;
        (void)ill_formed_at_token(c.at, "use of an undeclared identifier",
                                  "basic.lookup.unqual");
        for (analysed_declaration &d : declarations) {
            bool contains =
                d.node.first_token() <= c.at && c.at < d.node.end_token();
            if (contains && d.result != analysis_result::ill_formed)
                d.result = analysis_result::ill_formed;
        }
    }
}

void semantic_analysis::end_translation_unit()
{
    instantiate_pending();
    if (analyse_all_templates)
        analyse_unused_templates();
    check_late_undeclared_calls();
}

/* a template's own parameters as arguments (the form a template's own
   declaration uses: a parameter's type, a position) */
void semantic_analysis::own_arguments(const function_template &ft,
                                      owned_array<template_argument> &arguments)
{
    for (uint32_t i = 0; i < ft.parameter_count; i++) {
        entity_index p = template_parameter_entities[ft.first_parameter + i];
        const entity &x = entity_table[p];
        template_argument a;
        if (x.kind == entity::Kind::template_entity) {
            a.kind = template_argument::kind_t::template_name;
            a.template_entity = p;
            a.value = i;
        } else if (x.kind == entity::Kind::typedef_name) {
            a.type = x.type;
        } else {
            /* a non-type parameter: its position */
            a.kind = template_argument::kind_t::value;
            a.type = x.type;
            a.template_entity = p;
            a.value = i;
        }
        arguments.append(a);
    }
}

/* the class a refactoring reads the members of X<A> in, X a class template
   and A dependent: X's specialization with its own parameters */
entity_index semantic_analysis::pattern_class(SyntaxRef template_id,
                                              entity_index scope,
                                              bool qualified)
{
    SyntaxElement template_name =
        template_id.simple_template_id().template_name();
    if (!template_name)
        return {};
    uint32_t name = tokens.identifier(template_name.token());
    lookup_result x;
    if (qualified && scope)
        x = lookup_qualified(scope, name, lookup_filter::any);
    else
        x = lookup_unqualified(name, lookup_filter::any);
    entity_index held = x.entity;
    if (!held)
        held = x.unknown_entity;
    if (!held)
        return {};
    template_ref t = class_template_of(held);
    if (!t)
        return {};
    const function_template ft = function_templates[t];
    if (!ft.is_class || ft.is_alias || !ft.parameter_count || !ft.definition)
        return {};
    owned_array<template_argument> arguments;
    own_arguments(ft, arguments);
    scoped_value<unsigned> quiet(diagnostics.suppressed,
                                 diagnostics.suppressed + 1);
    scoped_value<uint32_t> complete(require_complete_class, 1);
    entity_index c{};
    (void)instantiate_class(ft.declaration, t, arguments.data(),
                            ft.parameter_count, c);
    return c;
}

/* A template nobody used is analysed per specialization or not at all
   ([temp.inst]); a refactoring has to look at its definition, so it is
   instantiated with its own template parameters as the arguments (the form
   a template's own declaration uses: a parameter's type, a position).
   What the dependent arguments make the analysis refuse is left: the names
   it looked up before refusing are bound. */
void semantic_analysis::analyse_unused_templates()
{
    scoped_value<bool> everything(analysing_everything, true);
    for (size_t k = 0; k < function_templates.size(); k++) {
        const function_template ft =
            function_templates[template_ref::at(static_cast<uint32_t>(k))];
        if (ft.is_alias || ft.is_variable || ft.unusable || !ft.definition)
            continue;
        if (ft.primary) {
            /* an explicit or partial specialization of a class: defined at
               the first use of an instantiation it matches, so with its
               own arguments */
            if (!ft.is_class || !ft.pattern_count)
                continue;
            const source_files::entry *home = tokens.pp.files.find(
                tokens[ft.declaration.first_token()].location);
            if (!home || home->system_header)
                continue;
            scoped_value<unsigned> quiet(diagnostics.suppressed,
                                         diagnostics.suppressed + 1);
            entity_index sc{};
            scoped_value<uint32_t> complete(require_complete_class, 1);
            /* (a copy: instantiating appends to template_arguments) */
            owned_array<template_argument> pattern;
            for (uint32_t i = 0; i < ft.pattern_count; i++)
                pattern.append(template_arguments[ft.first_pattern + i]);
            (void)instantiate_class(ft.declaration, ft.primary, pattern.data(),
                                    ft.pattern_count, sc);
            continue;
        }
        if (!ft.parameter_count)
            continue;
        /* (a library's templates are not the refactoring's) */
        const source_files::entry *file =
            tokens.pp.files.find(tokens[ft.declaration.first_token()].location);
        if (!file || file->system_header)
            continue;
        owned_array<template_argument> arguments;
        own_arguments(ft, arguments);
        entity_index c{};
        /* (a template its own parameters make ill-formed is no error of
           the program's) */
        scoped_value<unsigned> quiet(diagnostics.suppressed,
                                     diagnostics.suppressed + 1);
        if (ft.is_class)
            (void)instantiate_class(ft.definition,
                                    template_ref::at(static_cast<uint32_t>(k)),
                                    arguments.data(), ft.parameter_count, c);
        else
            (void)instantiate(ft.definition, ft.entity, arguments.data(),
                              ft.parameter_count, c);
    }
    scoped_value<unsigned> quiet(diagnostics.suppressed,
                                 diagnostics.suppressed + 1);
    speculative_bodies = 4 * postponed_bodies.size() + 1024;
    instantiate_pending();
    /* the member classes of the specializations: each is defined where a
       use needs it complete ([temp.inst]/2), and a refactoring needs them
       all (what defining one declares or instantiates is done in turn) */
    scoped_value<uint32_t> complete(require_complete_class, 1);
    for (size_t k = 0; k < deferred_member_classes.size();) {
        const deferred_member_class d = deferred_member_classes[k];
        const source_files::entry *file =
            tokens.pp.files.find(tokens[d.specifier.first_token()].location);
        if (!file || file->system_header) {
            k++;
            continue;
        }
        if (!define_deferred_member_class(d.member, true))
            k++;
        instantiate_pending();
    }
}

void semantic_analysis::translation_unit()
{
    begin_translation_unit();
    owned_array<node_index> all;
    tree.declarations(&all);
    analyse_declarations(all.data(), all.size());
    end_translation_unit();
}

} // namespace cplusplus
