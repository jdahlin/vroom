/*
 * name-lookup.cpp: [basic.lookup] Name lookup.
 *
 * [basic.lookup]/1: "Name lookup associates the use of a name with a set of
 * declarations of that name.  ... The name lookup rules apply uniformly to
 * all names (including typedef-names, namespace-names, and class-names)
 * wherever the grammar allows such names in the context discussed by a
 * particular rule."
 *
 * A scope is the entity whose names are bound in it: a namespace (0 is the
 * global namespace), a class, an enumeration, a block or function parameter
 * scope.  A function's parameter scope is enclosed by the function, which
 * is enclosed by its class or namespace, so a member function defined
 * outside its class searches the class ([basic.lookup.unqual]/8) and a
 * namespace member defined outside its namespace the namespace (/6) by
 * following entity::enclosing.
 *
 * An overload set is not a result yet ([over]): a name that finds functions
 * of more than one namespace is unknown, and so is one a declaration that
 * was not analysed may have declared (hold_names).
 */
#include <algorithm>
#include "../../cplusplus-internal.h"
#include "frontend/cplusplus/sema.h"

namespace cplusplus
{

bool semantic_analysis::is_namespace(entity_index s) const
{
    return !s || entity_table[s].kind == entity::Kind::namespace_entity;
}

entity_index semantic_analysis::enclosing_namespace(entity_index s) const
{
    while (!is_namespace(s))
        s = entity_table[s].enclosing;
    return s;
}

bool semantic_analysis::namespace_encloses(entity_index n,
                                           entity_index inner) const
{
    for (;; inner = entity_table[inner].enclosing) {
        if (inner == n)
            return true;
        if (!inner)
            return false;
    }
}

bool semantic_analysis::declared_in_scope_of(entity_index e,
                                             entity_index scope) const
{
    entity_index home = entity_table[e].enclosing;
    while (home != scope && home && entity_table[home].inline_)
        home = entity_table[home].enclosing;
    return home == scope;
}

/* [namespace.udir]/2: "During unqualified name lookup, the names appear as
   if they were declared in the nearest enclosing namespace which contains
   both the using-directive and the nominated namespace." */
entity_index semantic_analysis::common_namespace(entity_index a,
                                                 entity_index b) const
{
    while (!namespace_encloses(a, b))
        a = entity_table[a].enclosing;
    return a;
}

/* [basic.link]/4: "An unnamed namespace or a namespace declared directly
   or indirectly within an unnamed namespace has internal linkage." */
bool semantic_analysis::within_unnamed_namespace(entity_index n) const
{
    for (; n; n = entity_table[n].enclosing)
        if (entity_table[n].kind == entity::Kind::namespace_entity &&
            !entity_table[n].name)
            return true;
    return false;
}

/*
 * The declaration of the name in the scope itself, as the filter sees it.
 * [basic.scope.hiding]/2: "If a class name or enumeration name and a variable,
 * data member, function, or enumerator are declared in the same declarative
 * region (in any order) with the same name ..., the class or enumeration name
 * is hidden wherever the variable, data member, function, or enumerator name is
 * visible."  The name is bound to the one that hides, which keeps the hidden
 * class or enumeration (entity::hidden_type) for the lookups that ignore
 * non-type names.
 */
__attribute__((noinline)) entity_index
semantic_analysis::using_hidden_type_of(entity_index scope, uint32_t name) const
{
    entity_index hidden = {};
    for (const UsingHiddenType &u : using_hidden_types)
        if (u.scope == scope && u.name == name)
            hidden = u.hidden;
    return hidden;
}

entity_index semantic_analysis::declared_in(entity_index scope, uint32_t name,
                                            lookup_filter filter) const
{
    entity_index e = entity_table.find(scope, name);
    /* [temp.variadic]/7: in a pack expansion's pattern analysed for one
       element, a pack's name is that element (variadic-template.cpp) */
    if (e && expanding && entity_table[e].kind == entity::Kind::pack &&
        expansion_element < entity_table[e].member_count)
        e = pack_elements[entity_table[e].value + expansion_element];
    if (!e || filter == lookup_filter::any ||
        entity_table[e].kind == entity::Kind::none)
        return e;
    entity::Kind kind = entity_table[e].kind;
    bool is_type = kind == entity::Kind::class_type ||
                   kind == entity::Kind::enumeration ||
                   kind == entity::Kind::typedef_name;
    bool is_namespace_name = kind == entity::Kind::namespace_entity;
    entity_index hidden = entity_table[e].details().hidden_type;
    if (!hidden && !is_type && !is_namespace_name)
        hidden = using_hidden_type_of(scope, name);
    switch (filter) {
    case lookup_filter::types:
        if (is_type)
            return e;
        return hidden;
    case lookup_filter::scopes:
        if (is_type || is_namespace_name)
            return e;
        return hidden;
    case lookup_filter::namespaces:
        if (is_namespace_name)
            return e;
        return 0;
    default:
        return e;
    }
}

const char *
semantic_analysis::unknown_name_subclause(const lookup_result &r,
                                          const char *otherwise) const
{
    if (!r.unknown_entity && r.unknown_because)
        return r.unknown_because;
    return unknown_name_subclause(r.unknown_entity, otherwise);
}

const char *
semantic_analysis::unknown_name_subclause(entity_index e,
                                          const char *otherwise) const
{
    /* a name a refused declaration held: that declaration's reason (a
       use of it must not hide it), else, for a template's name, [temp.names]/1: "A
       template specialization ... can be referred to by a template-id" */
    if (e && entity_table[e].details().held_because)
        return entity_table[e].details().held_because;
    if (e && entity_table[e].held_by_template)
        return "temp.names";
    return otherwise;
}

void semantic_analysis::note_held(entity_index e)
{
    held_pending.append(e);
    /* a local declaration refused inside a body: the names after it need
       the reason now, not when the whole declaration ends */
    if (!entity_table[e].details().held_because &&
        unsupported.size() > declaration_refusals)
        entity_table.set(entity_table[e], &entity_details::held_because,
                         unsupported[declaration_refusals].subclause);
}

/* scope's names are not all known from now on, for the reason the
   declaration being analysed is refused for */
void semantic_analysis::note_unknown_scope(entity_index scope)
{
    entity_table[scope].unknown_names = true;
    unknown_scopes_pending.append(scope);
    if (!entity_table[scope].details().unknown_because &&
        unsupported.size() > declaration_refusals)
        entity_table.set(entity_table[scope], &entity_details::unknown_because,
                         unsupported[declaration_refusals].subclause);
}

/* a name that the member function templates, or the constructor
   templates, of scope hold: no entity of its own kind ([temp.over]/1),
   noted for the declaration analysed */
entity_index semantic_analysis::make_held_name(uint32_t name,
                                               entity_index scope)
{
    entity_index held = entity_table.make(entity::Kind::none, name, scope);
    entity_table[held].held_by_template = true;
    note_held(held);
    return held;
}

/* a name that is not known, and the subclause whose rules would tell
   (the first reason stays) */
void semantic_analysis::mark_unknown(lookup_result &r, const char *because,
                                     entity_details::HeldCause by) const
{
    r.unknown = true;
    if (!r.unknown_because) {
        r.unknown_because = because;
        r.unknown_by = by;
    }
}

/* why a scope's names are not all known: the refusal of the declaration
   that made them so, else the using-directive's */
const char *semantic_analysis::unknown_scope_subclause(entity_index s) const
{
    if (entity_table[s].details().unknown_because)
        return entity_table[s].details().unknown_because;
    return "namespace.udir";
}

/* the functions of e's overload chain are declared after the template
   being instantiated */
bool semantic_analysis::all_past_horizon(entity_index e) const
{
    for (entity_index o : overloads_of(e)) {
        uint32_t d = entity_table[o].first_declaration;
        if (entity_table[o].kind != entity::Kind::function || !d ||
            entity_table.declaration(d).node.first_token() <= lookup_horizon)
            return false;
    }
    return true;
}

/* the first token of e's first declaration (an alias template's name is
   held by an entity that has its template's alone); 0 if neither */
token_index semantic_analysis::declaring_token(entity_index e) const
{
    if (uint32_t d = entity_table[e].first_declaration)
        return entity_table.declaration(d).node.first_token();
    if (template_ref a = alias_template_of(e))
        return function_templates[a].declaration.first_token();
    return 0;
}

bool semantic_analysis::declared_around(entity_index space, uint32_t name) const
{
    while (space) {
        space = entity_table[space].enclosing;
        entity_index e = declared_in(space, name, lookup_filter::any);
        /* (one the definition's lookup sees) */
        if (e && !all_past_horizon(e))
            return true;
    }
    return false;
}

/* [basic.scope.pdecl]/7.2, [basic.lookup.elab]/2: an elaborated-type-specifier
   "class-key identifier" used in a declaration (class IO &) declares the
   class in the smallest enclosing namespace.  One written in a template's
   member before end, which the analysis has not analysed yet (YAMLTraits.h's
   has_ScalarEnumerationTraits names class IO before IO's own declaration),
   still declared the name there: a class-key and the name, followed by
   what follows a type in an abstract declarator (&, &&, *, )), not by
   what makes it a definition, a declaration of its own or a
   template-parameter ({ : ; < :: , > =) */
bool semantic_analysis::named_by_elaborated_specifier(uint32_t name,
                                                      token_index end) const
{
    /* OPTIMIZATION: the tokens are scanned once, as far as asked */
    for (token_index t = elaborated_scanned; t + 2 < end; t++) {
        elaborated_scanned = t + 1;
        if (tokens[t].kind != token_kind::keyword)
            continue;
        standard_keyword key = syntax_parser.keyword_of(tokens[t]);
        if (key != standard_keyword::class_ &&
            key != standard_keyword::struct_ && key != standard_keyword::union_)
            continue;
        token_index id = t + 1;
        if (tokens[id].kind != token_kind::identifier)
            continue;
        token_index next = id + 1;
        if (tokens[next].kind != token_kind::operator_or_punctuator)
            continue;
        switch (preprocessing_op_or_punc_primary(tokens[next].op_or_punc)) {
        case preprocessing_op_or_punc::AMPERSAND:
        case preprocessing_op_or_punc::AMPERSAND_AMPERSAND:
        case preprocessing_op_or_punc::STAR:
        case preprocessing_op_or_punc::RIGHT_PARENTHESIS: {
            uint32_t at = tokens.identifier(id);
            while (elaborated_first.size() <= at)
                elaborated_first.append(0);
            if (!elaborated_first[at])
                elaborated_first[at] = t.index() + 1;
            break;
        }
        default:
            break;
        }
    }
    return name < elaborated_first.size() && elaborated_first[name] &&
           elaborated_first[name] + 2 < end.index() + 1;
}

void semantic_analysis::found_also(lookup_result &r, entity_index e,
                                   entity_index in) const
{
    if (entity_table[e].kind == entity::Kind::none) {
        r.unknown = true;
        if (!r.unknown_entity) {
            r.unknown_entity = e;
            r.unknown_by = entity_table[e].details().held_by;
        }
        return;
    }
    if (!r.entity) {
        r.entity = e;
        r.found_in = in;
        return;
    }
    if (r.entity == e)
        return;
    /* names of one type: [dcl.typedef]/1 "a typedef-name is thus a synonym for
       another type.  A typedef-name does not introduce a new type the way a
       class declaration or enum declaration does", so a class and typedef-names
       for it found in different namespaces do not make the name ambiguous
       (clang; CWG issue 407).  The class or enumeration itself is the result
       when it is among them */
    {
        auto names_type = [&](entity_index x) {
            entity::Kind k = entity_table[x].kind;
            return k == entity::Kind::typedef_name ||
                   k == entity::Kind::class_type ||
                   k == entity::Kind::enumeration;
        };
        if (names_type(r.entity) && names_type(e) &&
            entity_table[r.entity].type == entity_table[e].type) {
            if (entity_table[r.entity].kind == entity::Kind::typedef_name &&
                entity_table[e].kind != entity::Kind::typedef_name) {
                r.entity = e;
                r.found_in = in;
            }
            return;
        }
    }
    /* [namespace.udir]/6 (a note): "If name lookup finds a declaration for a
       name in two different namespaces, and the declarations do not declare the
       same entity and do not declare functions or function templates, the use
       of the name is ill-formed".  Functions of two namespaces are an overload
       set */
    if (entity_table[r.entity].kind == entity::Kind::function &&
        entity_table[e].kind == entity::Kind::function)
        mark_unknown(r, "namespace.udir");
    else
        r.ambiguous = true;
}

namespace
{

/* a namespace a using-directive made visible, and the namespace its names
   appear in ([namespace.udir]/2) */
struct visible_namespace {
    entity_index nominated = 0;
    entity_index appears_in = 0;
};

} // namespace

/* the entity the member definition being analysed binds to name as its
   template parameter, where class s's scope is searched; 0 if none.  A
   member of the class of that name hides it ([temp.local]/7). */
entity_index semantic_analysis::renamed_parameter(entity_index s, uint32_t name,
                                                  lookup_filter filter) const
{
    renamed_by_class.update(
        renamed_member_definitions,
        [](const renamed_member_definition &d) { return d.member_of; });
    for (uint32_t r = renamed_by_class.first(s); r;
         r = renamed_by_class.after(r)) {
        const renamed_member_definition &d = renamed_member_definitions[r - 1];
        /* (the current declaration is the definition, its
           template-declaration or a part of it) */
        if (d.member_of != s ||
            current_declaration.first_token() >= d.definition.end_token() ||
            current_declaration.end_token() <= d.definition.first_token())
            continue;
        entity_index own = declared_in(d.names, name, filter);
        if (!own)
            continue;
        bool class_parameter = false;
        for (uint32_t i = 0; i < d.parameter_count; i++)
            if (entity_table[template_parameter_entities[d.class_parameters +
                                                         i]]
                    .name == name)
                class_parameter = true;
        if (class_parameter || !entity_table.find(s, name))
            return own;
    }
    return 0;
}

/*
 * [basic.lookup.unqual]/1: "In all the cases listed in
 * [basic.lookup.unqual], the scopes are searched for a declaration in the
 * order listed in each of the respective categories; name lookup ends as
 * soon as a declaration is found for the name.  If no declaration is found,
 * the program is ill-formed."  /2: "The declarations from the namespace
 * nominated by a using-directive become visible in a namespace enclosing
 * the using-directive; see [namespace.udir].  For the purpose of the
 * unqualified name lookup rules described in [basic.lookup.unqual], the
 * declarations from the namespace nominated by the using-directive are
 * considered members of that enclosing namespace."
 *
 * The scopes from the current one out: a block and the blocks around it (/6),
 * the function's parameters, for a member function its class and the class's
 * bases (/8, [class.member.lookup]), the classes around a nested class (/7),
 * then each enclosing namespace up to the global one.  The using-directives of
 * each scope passed take effect in the namespace [namespace.udir]/2 names,
 * which is one of the enclosing namespaces still to be searched;
 * [namespace.udir]/4: "For unqualified lookup, the using-directive is
 * transitive: if a scope contains a using-directive that nominates a second
 * namespace that itself contains using-directives, the effect is as if the
 * using-directives from the second namespace also appeared in the first."
 */
semantic_analysis::lookup_result
semantic_analysis::lookup_unqualified(uint32_t name, lookup_filter filter) const
{
    lookup_result r;
    owned_array<visible_namespace> visible;
    /* [basic.scope.class]: in a member-specification, the names its
       members declared before */
    entity_index first = current_scope;
    if ((is_namespace(first) ||
         (first == template_member_scope &&
          is_namespace(entity_table[first].enclosing))) &&
        defining_class)
        first = defining_class;
    /* (a member class template's specialization, defined in its
       enclosing class's scope: the specialization's first) */
    for (entity_index s = defining_class; s && !is_namespace(first);
         s = entity_table[s].enclosing)
        if (entity_table[s].enclosing == first) {
            first = defining_class;
            break;
        }
    bool from_alias = false;
    for (entity_index s = first;; s = lexical_parent(s)) {
        if (substituted_alias.scope && s == substituted_alias.scope)
            from_alias = true;
        bool locus = from_alias && s == substituted_alias.owner;
        /* OPTIMIZATION: the closure of the first scope with directives,
           once per scope, horizon and number of directives */
        bool closure_cached = false;
        bool store_closure = false;
        if (entity_table[s].has_using_directive && visible.empty()) {
            DirectiveClosure &c = directive_closures[s.index() & 63];
            if (c.scope == s && c.horizon == lookup_horizon &&
                c.directives == using_directives.size()) {
                for (uint32_t k = 0; k < c.count; k++)
                    visible.append(
                        {.nominated = directive_closure_pool[c.first + 2 * k],
                         .appears_in =
                             directive_closure_pool[c.first + 2 * k + 1]});
                closure_cached = true;
            } else {
                store_closure = true;
            }
        }
        if (entity_table[s].has_using_directive && !closure_cached) {
            entity_index from = enclosing_namespace(s);
            /* the directives of s, and of each namespace they nominate
               (visible grows as they are added) */
            size_t next = visible.size();
            using_directives_by_scope.update(
                using_directives,
                [](const using_directive_record &u) { return u.scope; });
            for (uint32_t i = using_directives_by_scope.first(s); i;
                 i = using_directives_by_scope.after(i)) {
                const using_directive_record &u = using_directives[i - 1];
                /* (a block's directive is the body's own, in an
                   instantiation analysed with the template's horizon:
                   libc++'s using namespace chrono; in
                   __convert_to_timespec) */
                if (lookup_horizon && u.at && u.at > lookup_horizon &&
                    is_namespace(s))
                    continue;
                visible.append(
                    {.nominated = u.nominated,
                     .appears_in = common_namespace(from, u.nominated)});
            }
            for (; next < visible.size(); next++) {
                entity_index n = visible[next].nominated;
                if (!entity_table[n].has_using_directive)
                    continue;
                for (uint32_t i = using_directives_by_scope.first(n); i;
                     i = using_directives_by_scope.after(i)) {
                    const using_directive_record &u = using_directives[i - 1];
                    if (lookup_horizon && u.at && u.at > lookup_horizon)
                        continue;
                    visible_namespace v = {
                        .nominated = u.nominated,
                        .appears_in = common_namespace(from, u.nominated)};
                    bool seen = false;
                    for (const visible_namespace &other : visible)
                        if (other.nominated == v.nominated &&
                            other.appears_in == v.appears_in)
                            seen = true;
                    if (!seen)
                        visible.append(v);
                }
            }
            if (store_closure) {
                DirectiveClosure &closure_store =
                    directive_closures[s.index() & 63];
                if (directive_closure_pool.size() > (1u << 20)) {
                    directive_closure_pool.resize(0);
                    for (DirectiveClosure &c : directive_closures)
                        c.directives = UINT32_MAX;
                }
                closure_store.scope = s;
                closure_store.horizon = lookup_horizon;
                closure_store.directives =
                    static_cast<uint32_t>(using_directives.size());
                closure_store.first =
                    static_cast<uint32_t>(directive_closure_pool.size());
                closure_store.count = static_cast<uint32_t>(visible.size());
                for (const visible_namespace &v : visible) {
                    directive_closure_pool.append(v.nominated);
                    directive_closure_pool.append(v.appears_in);
                }
            }
        }
        if (is_namespace(s)) {
            entity_index e = declared_in(s, name, filter);
            /* (the alias's own name: an enclosing namespace's is meant;
               what else is declared after it is the horizon's) */
            if (e && locus && declaring_token(e) == substituted_alias.first)
                e = 0;
            /* [temp.dep.candidate]/1: functions all declared after the
               template are not in its definition's lookup, which goes on
               to the enclosing namespaces when one declares the name */
            if (e && lookup_horizon && all_past_horizon(e) &&
                declared_around(s, name)) {
                horizon_hidden++;
                e = 0;
            }
            if (e)
                found_also(r, e, s);
            if (e && collected_names)
                collected_names->append(e);
            for (const visible_namespace &v : visible) {
                if (v.appears_in != s)
                    continue;
                e = declared_in(v.nominated, name, filter);
                /* [basic.scope.pdecl]: a type the nominated namespace
                   declares after the point of lookup is not there yet */
                if (e && lookup_horizon &&
                    entity_table[e].kind != entity::Kind::function &&
                    declaring_token(e) > lookup_horizon)
                    e = entity_index();
                if (e && collected_names)
                    collected_names->append(e);
                if (e)
                    found_also(r, e, v.nominated);
                else if (entity_table[v.nominated].unknown_names)
                    mark_unknown(
                        r, unknown_scope_subclause(v.nominated),
                        entity_table[v.nominated].details().unknown_by);
            }
        } else if (entity_table[s].kind == entity::Kind::class_type) {
            if (entity_index own = renamed_parameter(s, name, filter)) {
                found_also(r, own, s);
                break;
            }
            if (filter == lookup_filter::non_members) {
                if (r.unknown || r.ambiguous || !s)
                    break;
                continue;
            }
            /* [class.member.lookup]: a class scope's lookup includes its
               bases'; an ambiguous one finds nothing analysis uses */
            bool ambiguous = false;
            /* (the scope's own binding, a template-parameter's name
               included: [temp.local]) */
            require_complete(s);
            entity_index e = declared_in(s, name, filter);
            if (!e)
                e = base_member_lookup(s, name, ambiguous, filter);
            /* (a member alias template named as a template of an
               enclosing scope, or of a base, in its own type-id) */
            if (e && locus && entity_table[e].enclosing == s &&
                declaring_token(e) >= substituted_alias.first)
                e = base_member_lookup(s, name, ambiguous, filter);
            /* [temp.dep]/3: a dependent base is not examined in a template
               definition or its instantiation, but an explicit specialization
               of a member (specialized_member) is neither. */
            bool unknown = false;
            if ((e || ambiguous) && !specialized_member &&
                in_dependent_base_only(s, name, unknown)) {
                e = 0;
                ambiguous = false;
                /* (clang's -fms-compatibility finds a name
                   of a dependent base that nothing else declares) */
                if (tokens.files.behavior.microsoft_compatibility)
                    unknown = true;
            }
            if (unknown)
                mark_unknown(r, "temp.dep");
            /* (not when a dependent base, which this lookup does not
               examine, is among those that have the name: [temp.dep]/3) */
            if (ambiguous && !unknown &&
                proven_member_ambiguity(s, name, filter)) {
                r.ambiguous = true;
                r.naming_class = s;
            } else if (ambiguous)
                mark_unknown(r, "class.member.lookup");
            else if (e) {
                /* the class or base the member is declared in; an
                   injected-class-name ([class.pre]/2: this class's or a
                   base's) is in that class's own scope, not the namespace
                   the class is a member of */
                entity_index in = entity_table[e].enclosing;
                if (entity_table[e].kind == entity::Kind::class_type &&
                    entity_table.find(e, name) == e)
                    in = e;
                if (entity_table.find(in, name) == e)
                    e = declared_in(in, name, filter);
                if (e && !r.entity)
                    r.naming_class = s;
                if (e)
                    found_also(r, e, in);
            }
        } else {
            entity_index e = declared_in(s, name, filter);
            if (e)
                found_also(r, e, s);
        }
        /* a scope with names analysis did not follow: one not found so
           far may be among them */
        if (!r.entity && entity_table[s].unknown_names)
            mark_unknown(r, unknown_scope_subclause(s),
                         entity_table[s].details().unknown_by);
        if (r.entity || r.unknown || r.ambiguous || !s)
            break;
    }
    /* [temp.res]/10: "If a name does not depend on a template-parameter
       (as defined in [temp.dep]), a declaration (or set of declarations)
       for that name shall be in scope at the point where the name appears
       in the template definition".  An instantiation analyses the
       definition again later: a namespace's declaration after the
       template, which the template's lookup would not find, makes what
       the name denotes not known (a dependent call's lookup at the point
       of instantiation, [temp.dep.candidate], is not told apart) */
    if (lookup_horizon && r.entity && is_namespace(r.found_in)) {
        bool late = false, early = false, functions = true;
        for (entity_index overload : overloads_of(r.entity)) {
            uint32_t d = entity_table[overload].first_declaration;
            if (d &&
                entity_table.declaration(d).node.first_token() > lookup_horizon)
                late = true;
            else
                early = true;
            if (entity_table[overload].kind != entity::Kind::function) {
                functions = false;
                break;
            }
        }
        /* [temp.dep.candidate]/1: functions all declared after the
           template are not found from its definition; argument-dependent
           lookup at the point of instantiation decides (when no enclosing
           namespace declares the name, which the definition's lookup
           would find instead) */
        bool outer = declared_around(r.found_in, name);
        if (late && !early && !functions &&
            entity_table[r.entity].kind == entity::Kind::class_type &&
            named_by_elaborated_specifier(name, lookup_horizon))
            late = false;
        if (late && !early && functions && !outer && !r.unknown &&
            !r.ambiguous) {
            r.entity = 0;
            r.found_in = 0;
            horizon_hidden++;
        } else if (late) {
            if (early && functions && collected_names && !r.unknown &&
                !r.ambiguous)
                r.past_horizon = true;
            else
                mark_unknown(r, "temp.dep");
            if (!early && !functions && !outer && !r.ambiguous)
                r.declared_late = true;
        }
    }
    /* a pack named outside a pack expansion's pattern: ill-formed
       ([temp.variadic]/7) unless it is one analysis has no rules for */
    if (r.entity && entity_table[r.entity].kind == entity::Kind::pack)
        mark_unknown(r, "temp.variadic");
    if (r.unknown || r.ambiguous)
        r.entity = 0;
    /* [temp.dep]: a template argument's name, or a member of the current
       instantiation found from its scope ([temp.dep.type]/1) */
    if (r.entity &&
        (entity_table[r.entity].argument_bound ||
         (entity_table[r.found_in].kind == entity::Kind::class_type &&
          entity_table[r.found_in].instantiation)))
        argument_named = true;
    return r;
}

/* [basic.lookup.unqual]/1 for the callers that want one entity or none */
entity_index semantic_analysis::lookup(uint32_t name) const
{
    return lookup_unqualified(name, lookup_filter::any).entity;
}

/*
 * [namespace.qual]/2: "For a namespace X and name m, the namespace-qualified
 * lookup set S(X, m) is defined as follows: Let S'(X, m) be the set of all
 * declarations of m in X and the inline namespace set of X ... If S'(X, m) is
 * not empty, S(X, m) is S'(X, m); otherwise, S(X, m) is the union of S(N_i, m)
 * for all namespaces N_i nominated by using-directives in X and its inline
 * namespace set" (N_i for the standard's N with a subscript i).
 * [namespace.def]/8: "The inline namespace set of N is the transitive closure
 * of all inline namespaces in N."  [namespace.qual]/6: "During the lookup of a
 * qualified namespace member name, if the lookup finds more than one
 * declaration of the member, and if one declaration introduces a class name or
 * enumeration name and the other declarations introduce either the same
 * variable, the same enumerator, or a set of functions, the non-type name hides
 * the class or enumeration name if and only if the declarations are from the
 * same namespace; otherwise (the declarations are from different namespaces),
 * the program is ill-formed."  A namespace is searched once: one reached again
 * through a using-directive adds nothing ([namespace.qual]/2's example).
 */
semantic_analysis::lookup_result
semantic_analysis::lookup_in_namespace(entity_index n, uint32_t name,
                                       lookup_filter filter) const
{
    lookup_result r;
    owned_array<entity_index> searched;
    /* the namespaces whose S(N, m) is still to be added */
    owned_array<entity_index> work;
    work.append(n);
    while (!work.empty()) {
        entity_index x = work.back();
        work.resize(work.size() - 1);
        bool again = false;
        for (entity_index other : searched)
            if (other == x)
                again = true;
        if (again)
            continue;
        /* x and its inline namespace set */
        size_t first = searched.size();
        searched.append(x);
        for (size_t i = first; i < searched.size(); i++) {
            entity_index y = searched[i];
            if (!entity_table[y].has_using_directive)
                continue;
            for (const using_directive_record &u : using_directives) {
                const entity &nominated = entity_table[u.nominated];
                if (u.scope != y || !nominated.inline_ ||
                    nominated.enclosing != y)
                    continue;
                bool seen = false;
                for (entity_index other : searched)
                    if (other == u.nominated)
                        seen = true;
                if (!seen)
                    searched.append(u.nominated);
            }
        }
        bool found = false;
        for (size_t i = first; i < searched.size(); i++) {
            entity_index e = declared_in(searched[i], name, filter);
            if (!e) {
                if (entity_table[searched[i]].unknown_names)
                    mark_unknown(
                        r, unknown_scope_subclause(searched[i]),
                        entity_table[searched[i]].details().unknown_by);
                continue;
            }
            found_also(r, e, searched[i]);
            found = true;
        }
        if (found)
            continue;
        for (size_t i = first; i < searched.size(); i++) {
            entity_index y = searched[i];
            if (!entity_table[y].has_using_directive)
                continue;
            for (const using_directive_record &u : using_directives)
                if (u.scope == y)
                    work.append(u.nominated);
        }
    }
    if (r.unknown || r.ambiguous)
        r.entity = 0;
    return r;
}

/*
 * [class.member.lookup]/7: "If it is an invalid set, the program is
 * ill-formed": the lookup of name in class c, ambiguous by
 * base_member_lookup, is when the declarations are different entities
 * analysis knows, and the lookup takes every declaration (/4: another
 * construct's lookup ignores some kinds)
 */
bool semantic_analysis::proven_member_ambiguity(entity_index c, uint32_t name,
                                                lookup_filter filter) const
{
    if (filter != lookup_filter::any)
        return false;
    bool proven = false;
    if (dominant_member(c, name, proven))
        return false;
    return proven;
}

analysis_result semantic_analysis::ambiguous_member_name(token_index t)
{
    return ill_formed_at_token(t,
                               "a name whose member name lookup finds "
                               "different declarations in base class "
                               "subobjects that do not hide each other is "
                               "ambiguous, and the program is ill-formed",
                               "class.member.lookup");
}

/*
 * [basic.lookup.qual]/1: "The name of a class or namespace member or
 * enumerator can be referred to after the :: scope resolution operator
 * applied to a nested-name-specifier that denotes its class, namespace, or
 * enumeration."  [class.qual]/1: "If the nested-name-specifier of a
 * qualified-id nominates a class, the name specified after the
 * nested-name-specifier is looked up in the scope of the class
 * ([class.member.lookup])"; [namespace.qual]/1 for a namespace; an
 * enumeration's enumerators are the names of its scope ([dcl.enum]/11).
 */
semantic_analysis::lookup_result
semantic_analysis::lookup_qualified(entity_index scope, uint32_t name,
                                    lookup_filter filter) const
{
    if (is_namespace(scope))
        return lookup_in_namespace(scope, name, filter);
    lookup_result r;
    if (entity_table[scope].kind == entity::Kind::class_type) {
        bool ambiguous = false;
        entity_index e = class_member_lookup(scope, name, ambiguous, filter);
        if (ambiguous && proven_member_ambiguity(scope, name, filter)) {
            r.ambiguous = true;
            r.naming_class = scope;
            return r;
        }
        if (ambiguous) {
            mark_unknown(r, "class.member.lookup");
            return r;
        }
        if (!e && filter != lookup_filter::namespaces &&
            filter != lookup_filter::non_members) {
            /* [class.pre]/2: the injected-class-name is a member of its
               class, so of a class derived from it: the entity table has
               no entry for it, the class is it ([class.qual]/2: before a
               :: it names the class, not the constructor) */
            owned_array<entity_index> work;
            work.append(scope);
            while (!e && !work.empty()) {
                entity_index c = work.back();
                work.resize(work.size() - 1);
                if (entity_table[c].kind != entity::Kind::class_type)
                    continue;
                if (entity_table[c].name == name) {
                    e = c;
                    break;
                }
                const entity &cx = entity_table[c];
                for (entity_index base : bases_of(cx))
                    work.append(
                        type_table[entity_table[base].type.unqualified()]
                            .entity);
            }
            if (e) {
                found_also(r, e, entity_table[e].enclosing);
                r.naming_class = scope;
                return r;
            }
        }
        if (!e)
            return r;
        entity_index in = entity_table[e].enclosing;
        if (entity_table.find(in, name) == e)
            e = declared_in(in, name, filter);
        if (e)
            found_also(r, e, in);
    } else {
        entity_index e = declared_in(scope, name, filter);
        if (e)
            found_also(r, e, scope);
    }
    if (r.unknown || r.ambiguous)
        r.entity = 0;
    return r;
}

/*
 * [basic.lookup.argdep]/2: "For each argument type T in the function call,
 * there is a set of zero or more associated namespaces and a set of zero or
 * more associated entities (other than namespaces) to be considered. ...
 * Typedef names and using-declarations used to specify the types do not
 * contribute to this set. The sets of namespaces and entities are determined in
 * the following way: (2.1) If T is a fundamental type, its associated sets of
 * namespaces and entities are both empty. (2.2) If T is a class type (including
 * unions), its associated entities are: the class itself; the class of which it
 * is a member, if any; and its direct and indirect base classes.  Its
 * associated namespaces are the innermost enclosing namespaces of its
 * associated entities. ... (2.3) If T is an enumeration type, its associated
 * namespace is the innermost enclosing namespace of its declaration, and its
 * associated entities are T and, if it is a class member, the member's class.
 * (2.4) If T is a pointer to U or an array of U, its associated namespaces and
 * entities are those associated with U. (2.5) If T is a function type, its
 * associated namespaces and entities are those associated with the function
 * parameter types and those associated with the return type. (2.6) If T is a
 * pointer to a member function of a class X, its associated namespaces and
 * entities are those associated with the function parameter types and return
 * type, together with those associated with X. (2.7) If T is a pointer to a
 * data member of class X, its associated namespaces and entities are those
 * associated with the member type together with those associated with X." A
 * parameter of reference type contributes what the type referred to does.
 */
bool semantic_analysis::associated_with(qualified_type t,
                                        owned_array<entity_index> &classes,
                                        owned_array<entity_index> &namespaces,
                                        bool complete) const
{
    auto add_namespace = [&](entity_index scope) {
        entity_index n = enclosing_namespace(scope);
        for (entity_index other : namespaces)
            if (other == n)
                return;
        namespaces.append(n);
    };
    const struct type &record = type_table[t.unqualified()];
    switch (record.kind) {
    case type::Kind::class_type: {
        entity_index c = record.entity;
        if (entity_table[c].kind != entity::Kind::class_type)
            return false;
        /* ([temp.inst]/1: its bases and friends are those of the specialization
           once defined: one named where no complete type was needed is
           defined now) */
        if (complete)
            require_complete(c);
        /* "if T is a class template specialization", also the entities
           associated with its template type arguments, and the templates
           and their classes or namespaces given as template template
           arguments (once: a class already met has them) */
        bool first_time = true;
        for (entity_index other : classes)
            if (other == c)
                first_time = false;
        if (first_time && entity_table[c].instantiation) {
            classes.append(c);
            add_namespace(entity_table[c].enclosing);
            for (uint32_t i = 0; i < specialization_argument_count(c); i++) {
                uint32_t pack = specialization_pack(c, i);
                uint32_t first = 0, end = 1;
                if (pack) {
                    first = 1;
                    end = pack;
                }
                for (uint32_t k = first; k < end; k++) {
                    const template_argument a =
                        specialization_template_argument(c, i, k);
                    if (a.kind == template_argument::kind_t::type) {
                        /* (one analysis cannot follow adds nothing) */
                        associated_with(a.type, classes, namespaces, false);
                    } else if (a.kind ==
                               template_argument::kind_t::template_name) {
                        entity_index named = entity_index_in(a.value);
                        entity_index in = entity_table[named].enclosing;
                        if (in &&
                            entity_table[in].kind == entity::Kind::class_type)
                            classes.append(in);
                        add_namespace(in);
                    }
                }
            }
            /* (the walk below takes c itself again for its bases) */
            for (size_t i = 0; i < classes.size(); i++)
                if (classes[i] == c) {
                    classes[i] = classes.back();
                    classes.resize(classes.size() - 1);
                    break;
                }
        }
        /* the class and its direct and indirect base classes, each once */
        /* (walked apart from classes: an enumeration's class is there
           without its bases) */
        owned_array<entity_index> work, walked;
        work.append(c);
        while (!work.empty()) {
            entity_index x = work.back();
            work.resize(work.size() - 1);
            bool again = false;
            for (entity_index other : walked)
                if (other == x)
                    again = true;
            if (again)
                continue;
            if (entity_table[x].kind != entity::Kind::class_type)
                return false;
            walked.append(x);
            bool seen = false;
            for (entity_index other : classes)
                if (other == x)
                    seen = true;
            if (!seen)
                classes.append(x);
            add_namespace(entity_table[x].enclosing);
            const entity &cx = entity_table[x];
            for (entity_index base_index : bases_of(cx))
                work.append(
                    type_table[entity_table[base_index].type.unqualified()]
                        .entity);
        }
        /* "the class of which it is a member, if any" */
        entity_index outer = entity_table[c].enclosing;
        if (outer && entity_table[outer].kind == entity::Kind::class_type) {
            bool seen = false;
            for (entity_index other : classes)
                if (other == outer)
                    seen = true;
            if (!seen)
                classes.append(outer);
            add_namespace(entity_table[outer].enclosing);
        }
        return true;
    }
    case type::Kind::enumeration: {
        entity_index e = record.entity;
        if (entity_table[e].kind != entity::Kind::enumeration)
            return false;
        add_namespace(entity_table[e].enclosing);
        /* "and, if it is a class member, the member's class": its hidden
           friends are found (/4.3) */
        entity_index outer = entity_table[e].enclosing;
        if (outer && entity_table[outer].kind == entity::Kind::class_type) {
            bool seen = false;
            for (entity_index other : classes)
                if (other == outer)
                    seen = true;
            if (!seen)
                classes.append(outer);
        }
        return true;
    }
    case type::Kind::pointer:
    case type::Kind::array:
    case type::Kind::lvalue_reference:
    case type::Kind::rvalue_reference:
    case type::Kind::block_pointer:
        return associated_with(record.operand, classes, namespaces, complete);
    case type::Kind::function: {
        checked_span<const qualified_type> parameters =
            type_table.parameters(t.unqualified());
        for (uint32_t i = 0; i < record.parameter_count; i++)
            if (!parameter_repeats(parameters, i) &&
                !associated_with(parameters[i], classes, namespaces, complete))
                return false;
        return associated_with(record.operand, classes, namespaces, complete);
    }
    case type::Kind::pointer_to_member:
        if (!associated_with(entity_table[record.entity].type, classes,
                             namespaces, complete))
            return false;
        return associated_with(record.operand, classes, namespaces, complete);
    default:
        return true;
    }
}

/* [basic.lookup.argdep]/2's associated entities and namespaces of the
   arguments' types: "If an associated namespace is an inline namespace,
   its enclosing namespace is also included in the set. If an associated
   namespace directly contains inline namespaces, those inline namespaces
   are also included in the set." */
bool semantic_analysis::associated_namespaces(
    const owned_array<qualified_type> &arguments,
    owned_array<entity_index> &classes,
    owned_array<entity_index> &namespaces) const
{
    for (qualified_type t : arguments)
        if (!associated_with(t, classes, namespaces))
            return false;
    /* the namespaces grow as inline namespaces and their enclosing ones
       are added */
    for (size_t i = 0; i < namespaces.size(); i++) {
        entity_index n = namespaces[i];
        auto add = [&](entity_index x) {
            for (entity_index other : namespaces)
                if (other == x)
                    return;
            namespaces.append(x);
        };
        if (n && entity_table[n].inline_)
            add(entity_table[n].enclosing);
        if (!entity_table[n].has_using_directive)
            continue;
        for (const using_directive_record &u : using_directives)
            if (u.scope == n && entity_table[u.nominated].inline_ &&
                entity_table[u.nominated].enclosing == n)
                add(u.nominated);
    }
    return true;
}

/*
 * [basic.lookup.argdep]/1: "When the postfix-expression in a function call is
 * an unqualified-id, other namespaces not considered during the usual
 * unqualified lookup may be searched, and in those namespaces, namespace-scope
 * friend function or function template declarations not otherwise visible may
 * be found."  /2: "If an associated namespace is an inline namespace, its
 * enclosing namespace is also included in the set. If an associated namespace
 * directly contains inline namespaces, those inline namespaces are also
 * included in the set."  /4: "When considering an associated namespace N, the
 * lookup is the same as the lookup performed when N is used as a qualifier
 * ([namespace.qual]) except that: (4.1) Any using-directives in N are ignored.
 * (4.2) All names except those of (possibly overloaded) functions and function
 * templates are ignored.  (4.3) Any namespace-scope friend functions or friend
 * function templates declared in classes with reachable definitions in the set
 * of associated entities are visible within their respective namespaces even if
 * they are not visible during an ordinary lookup."
 */
bool semantic_analysis::argument_dependent_lookup(
    uint32_t name, const owned_array<qualified_type> &arguments,
    owned_array<entity_index> &found, entity_index known,
    optional<owned_array<entity_index> &> templates,
    optional<entity_index &> held_by) const
{
    owned_array<entity_index> classes, namespaces;
    if (!associated_namespaces(arguments, classes, namespaces))
        return false;
    for (entity_index n : namespaces) {
        if (record_searches)
            note_search(n, name);
        entity_index e = entity_table.find(n, name);
        if (!e && entity_table[n].unknown_names)
            return false;
        /* (a name analysis holds: the one the caller found already, a
           function template's, is no other) */
        if (!e || e == known)
            continue;
        if (entity_table[e].kind == entity::Kind::none) {
            /* (4.2): a class or alias template's name (std::hash, beside a
               call of another hash) is ignored */
            if (!function_template_of(e) &&
                (class_template_of(e) || alias_template_of(e)))
                continue;
            /* [temp.over]/1: a function template's specializations are
               candidates too */
            if (!function_template_of(e)) {
                if (held_by)
                    held_by.value() = e;
                /* /4.2: a class, alias or variable template's name is
                   ignored */
                if (class_template_of(e) || alias_template_of(e) ||
                    variable_template_of(e))
                    continue;
                return false;
            }
            if (!templates) {
                if (held_by)
                    held_by.value() = e;
                return false;
            }
            bool listed = false;
            for (entity_index other : templates.value())
                if (other == e)
                    listed = true;
            if (!listed)
                templates.value().append(e);
            continue;
        }
        if (entity_table[e].kind != entity::Kind::function)
            continue;
        bool seen = false;
        for (entity_index other : found)
            if (other == e)
                seen = true;
        if (!seen)
            found.append(e);
    }
    /* /4.3: the friend functions of the associated classes not declared
       in their namespaces */
    /* (the associated classes' friends by the index of them by granting
       class, in declaration order: a scan of every friend was 4% of a V8
       TU's analysis) */
    friends_by_granting.update(
        friends, [](const friend_record &f) { return f.granting; });
    owned_array<uint32_t> granted;
    for (entity_index k : classes)
        for (uint32_t i = friends_by_granting.first(k); i;
             i = friends_by_granting.after(i))
            granted.append(i);
    std::sort(granted.begin(), granted.begin() + granted.size());
    for (size_t g = 0; g < granted.size(); g++) {
        if (g && granted[g] == granted[g - 1])
            continue;
        const friend_record &f = friends[granted[g] - 1];
        entity_index e = f.befriended;
        if (!e || entity_table[e].kind != entity::Kind::function ||
            entity_table[e].name != name)
            continue;
        bool visible = false;
        for (entity_index n : namespaces)
            if (n == entity_table[e].enclosing)
                visible = true;
        if (!visible)
            continue;
        for (entity_index o :
             overloads_of(entity_table.find(entity_table[e].enclosing, name)))
            if (o == e)
                visible = false;
        for (entity_index other : found)
            if (other == e)
                visible = false;
        if (visible)
            found.append(e);
    }
    return true;
}

/*
 * [expr.prim.id.qual]/1:
 *
 *     nested-name-specifier:
 *         ::
 *         type-name ::
 *         namespace-name ::
 *         decltype-specifier ::
 *         nested-name-specifier identifier ::
 *         nested-name-specifier template_opt simple-template-id ::
 *
 * [basic.lookup.qual]/1: "If a :: scope resolution operator in a
 * nested-name-specifier is not preceded by a decltype-specifier, lookup of
 * the name preceding that :: considers only namespaces, types, and
 * templates whose specializations are types.  If the name found does not
 * designate a namespace or a class, enumeration, or dependent type, the
 * program is ill-formed."  /3: "A name prefixed by the unary scope operator
 * :: is looked up in global scope".  The first name is looked up as an
 * unqualified name, each later one in the scope the names before it
 * nominate.  A simple-template-id names its class template's
 * specialization; a decltype-specifier has no rules yet.
 */
Analysed<semantic_analysis::nominated_scope>
semantic_analysis::nested_name_specifier(NestedNameSpecifier n,
                                         bool dependent_allowed,
                                         bool member_pointer,
                                         entity_index object_class)
{
    bool qualified = false;
    nominated_scope scope;
    size_t part_count = 0;
    for (auto counted : n.parts()) {
        (void)counted;
        part_count++;
    }
    size_t part_index = 0;
    if (n.global()) {
        scope.global = true;
        qualified = true;
    }
    for (auto part : n.parts()) {
        /* [dcl.mptr]/2: the class of a pointer to member may be incomplete:
           only its name is looked up, not its members ([basic.lookup.qual]/1) */
        bool incomplete_allowed = member_pointer && ++part_index == part_count;
        /* [temp.names]/4: template before a simple-template-id after a
           nested-name-specifier */
        if (part.has_template && !qualified)
            return not_supported_because(
                n, "basic.lookup.qual",
                "the keyword template in an unqualified nested-name-specifier");
        if (scope.dependent) {
            /* [temp.dep.type]/6: "A qualified-id in which the
               nested-name-specifier names a dependent type that is not the
               current instantiation" is a member of an unknown
               specialization, a dependent type (/9): Q::name.  Q::X<A>,
               a member template of it specialized, is one too, known by
               how the nested-name-specifier is written (an instantiation
               analyses it again in the substituted class) */
            if (part.name.is(syntax_kind::simple_template_id)) {
                scope.dependent = dependent_written_type(n);
                scope.pattern = {};
                break;
            }
            if (!part.name.is_identifier() || !part.scoped)
                return not_supported_because(
                    n, "temp.res",
                    "a dependent nested-name-specifier part that is no plain "
                    "name");
            scope.dependent = dependent_member_type(
                scope.dependent, tokens.identifier(part.name.token()));
            scope.pattern = {};
            continue;
        }
        bool template_id =
            part.name.is(syntax_kind::simple_template_id) && part.scoped;
        bool decltype_specifier =
            part.name.is(syntax_kind::decltype_specifier) && part.scoped &&
            !part.has_template;
        if (template_id || decltype_specifier) {
            type_index named = 0;
            if (template_id) {
                /* [temp.names]/1: a simple-template-id naming a class
                   template names the specialization ([temp.spec]/4), a
                   class; its members are looked up there ([class.qual]/1)
                   (its class is looked into: defined, even in a
                   specialization's head) */
                uint32_t declaring = declaring_specializations;
                declaring_specializations = 0;
                require_complete_class++;
                nested_template_id = true;
                /* [basic.lookup.qual]/1: cv-qualifiers on a class or alias
                   template specialization in a nested-name-specifier are
                   ignored. */
                Qualifiers ignored_cv = cv_none;
                analysis_result r = template_type(part.name, scope.entity,
                                                  qualified, named, ignored_cv);
                nested_template_id = false;
                require_complete_class--;
                declaring_specializations = declaring;
                if (r != analysis_result::well_formed)
                    return r;
            } else {
                /* [expr.prim.id.qual]/1: decltype-specifier ::
                   ([basic.lookup.qual]/1: not looked up as a name) */
                qualified_type decltype_named;
                VTRY(dr, decltype_type(part.name, decltype_named));
                named = decltype_named.unqualified();
            }
            /* a copy: require_complete below can grow type_table */
            const struct type st = type_table[named];
            if (st.kind == type::Kind::dependent && dependent_allowed) {
                /* (::X<A> is not looked up here: it stays unbound) */
                if (template_id && keep_instantiation_uses &&
                    !(scope.global && !scope.entity))
                    scope.pattern =
                        pattern_class(part.name, scope.entity, qualified);
                scope.entity = 0;
                scope.global = false;
                scope.dependent = named;
                qualified = true;
                continue;
            }
            /* [class.qual], [expr.prim.id.qual]/1: an enumeration's
               scope, its enumerators' names */
            if (st.kind == type::Kind::enumeration) {
                VTRY(defined, define_member_enumeration(st.entity));
                scope.entity = st.entity;
                scope.global = false;
                qualified = true;
                continue;
            }
            if (st.kind != type::Kind::class_type) {
                if (st.kind != type::Kind::dependent)
                    return ill_formed(n,
                                      "a nested-name-specifier shall name a "
                                      "class, enumeration, or namespace",
                                      "basic.lookup.qual");
                return not_supported_because(n, "temp.res",
                                             "a nested-name-specifier naming a "
                                             "dependent type");
            }
            require_complete(st.entity);
            const entity &x = entity_table[st.entity];
            if (!incomplete_allowed && !x.details().size &&
                st.entity != defining_class && !x.defined) {
                /* a specialization of a class template that has no
                   definition for it (no primary definition, no matching
                   partial specialization) is incomplete: a name looked up
                   in it is not found ([impl.clang] "incomplete type named
                   in nested name specifier"); in a requires-expression's
                   substitution that is the requirement not satisfied
                   ([expr.prim.req]/5) */
                if (undefined_specialization(st.entity))
                    return ill_formed(n,
                                      "a name cannot be looked up in an "
                                      "incomplete class: the class template "
                                      "has no definition for this "
                                      "specialization",
                                      "basic.lookup.qual");
                return not_supported_because(
                    n, "basic.lookup.qual",
                    "a nested-name-specifier naming an incomplete class");
            }
            scope.entity = st.entity;
            scope.global = false;
            qualified = true;
            continue;
        }
        if (!part.name.is_identifier() || !part.scoped) {
            /* [temp.names]: template before a simple-template-id */
            if (part.name.is(syntax_kind::simple_template_id))
                return not_supported_because(n, "temp.names",
                                             "a template-id in this position "
                                             "of a nested-name-specifier");
            return not_supported_because(
                n, "basic.lookup.qual",
                "a nested-name-specifier part that is not a plain name");
        }
        token_index t = part.name.token();
        uint32_t name = tokens.identifier(t);
        lookup_result r;
        if (qualified) {
            r = lookup_qualified(scope.entity, name, lookup_filter::scopes);
        } else {
            /* [basic.lookup.classref]/4: in a class member access the first
               name is looked up in the object's class first */
            if (object_class)
                r = lookup_qualified(object_class, name, lookup_filter::scopes);
            if (!r.entity && !r.ambiguous && !r.unknown)
                r = lookup_unqualified(name, lookup_filter::scopes);
        }
        if (r.ambiguous && r.naming_class)
            return ambiguous_member_name(t);
        if (r.ambiguous)
            return ill_formed_at_token(t,
                                       "a name found in two different "
                                       "namespaces whose declarations do not "
                                       "declare the same entity is ill-formed",
                                       "namespace.udir");
        /* a name that is not found may be one a declaration analysis has
           no rules for declared */
        if (r.unknown || !r.entity) {
            /* [temp.deduct]/8, /11.3: in a substitution, a name a complete
               class has no member of (T::EmptyTrait::value of a T without
               it) is a substitution failure */
            if (qualified && !r.unknown) {
                VTRY(missing, missing_member(t, scope.entity));
            }
            analysis_result refused = not_supported(n, "basic.lookup.qual");
            name_lookup_detail(t, r);
            return refused;
        }
        entity_index e = r.entity;
        /* (the name found, a typedef-name's as written) */
        used(t, e);
        if (entity_table[e].kind == entity::Kind::typedef_name) {
            /* [dcl.typedef]/1: "a typedef-name is thus a synonym for another
               type" */
            const struct type &named =
                type_table[entity_table[e].type.unqualified()];
            /* a template-parameter: a dependent type ([temp.dep.type]/9),
               whose members are looked up per specialization */
            if (named.kind == type::Kind::template_parameter ||
                named.kind == type::Kind::dependent) {
                if (!dependent_allowed)
                    return not_supported_because(
                        n, "temp.res",
                        "a dependent typedef-name in a nested-name-specifier "
                        "here");
                scope.entity = 0;
                scope.global = false;
                scope.dependent = entity_table[e].type.unqualified();
                qualified = true;
                continue;
            }
            if (named.kind != type::Kind::class_type &&
                named.kind != type::Kind::enumeration)
                return ill_formed_at_token(
                    t,
                    "the name found before :: shall designate a namespace "
                    "or a class, enumeration, or dependent type",
                    "basic.lookup.qual");
            e = named.entity;
        }
        if (entity_table[e].kind == entity::Kind::class_type)
            require_complete(e);
        if (entity_table[e].kind == entity::Kind::class_type &&
            !entity_table[e].details().size && entity_table[e].instantiation &&
            e != defining_class && !entity_table[e].defined) {
            uint32_t k = entity_table[e].instantiation.index();
            entity_index t_ent = instantiations.at_index(k).template_entity;
            template_ref ct = entity_table[t_ent].template_record;
            if (ct && !instantiations.at_index(k).defining) {
                entity_index done = e;
                /* (a copy: instantiate_class may grow template_arguments) */
                owned_array<template_argument> arguments;
                for (uint32_t i = 0;
                     i < instantiations.at_index(k).argument_count; i++)
                    arguments.append(
                        template_arguments
                            [instantiations.at_index(k).first_argument + i]);
                VTRY(ir, instantiate_class(
                             n, ct, arguments.data(),
                             instantiations.at_index(k).argument_count, done));
            }
        }
        /* [temp.inst]/2: a specialization named only (lazy) is defined
           where its members are looked up */
        if (entity_table[e].kind == entity::Kind::class_type &&
            !incomplete_allowed) {
            complete_instantiation(e);
            /* (one that waits for the class being defined, named in its
               member-specification: its members are needed now, [impl.clang] clang
               instantiates it here) */
            uint32_t record = entity_table[e].instantiation.number();
            if (record && !entity_table[e].defined &&
                !entity_table[e].details().size &&
                !instantiations[instantiation_ref::from_number(record)]
                     .defining &&
                instantiations[instantiation_ref::from_number(record)]
                        .specialization == e) {
                entity_index done = e;
                VTRY(dr, define_class_outside(n, record - 1, done));
            }
            /* (a member class of a specialization naming the class being
               defined, base<D>::result in D: deferred with it, needed
               here) */
            if (!entity_table[e].defined && !entity_table[e].details().size)
                define_deferred_member_class(e, true);
        }
        const entity &x = entity_table[e];
        if (x.kind == entity::Kind::class_type) {
            /* [basic.lookup.qual]/1 with [class.qual]: the class's members
               are looked up, so it is complete or being defined */
            if (!incomplete_allowed && !x.details().size &&
                e != defining_class && !x.defined) {
                /* [temp.deduct]/8: in a substitution, a member of a class
                   that is no specialization and has no definition is a
                   failure of deduction (a partial specialization's
                   enable_if_t<T::k> where T is only declared) */
                bool open = false;
                for (entity_index c = defining_class; c;
                     c = entity_table[c].enclosing)
                    if (c == e)
                        open = true;
                /* (a member class is left refused: of a class template's
                   specialization its use is a hard error, [impl.clang]) */
                bool member = x.enclosing && entity_table[x.enclosing].kind ==
                                                 entity::Kind::class_type;
                if (substituting && !open && !member &&
                    !x.instantiation.number())
                    return analysis_result::ill_formed;
                return not_supported_because(
                    n, "basic.lookup.qual",
                    "a member lookup in a class that is not yet defined");
            }
        } else if (x.kind != entity::Kind::namespace_entity &&
                   x.kind != entity::Kind::enumeration) {
            return not_supported_because(n, "basic.lookup.qual",
                                         "a nested-name-specifier naming no "
                                         "class, namespace or enumeration");
        }
        /* [class.access]/4: access applies to the name used, so a
           typedef-name's (a template parameter's too), not that of the
           class it denotes */
        const entity &used_name = entity_table[r.entity];
        if (used_name.kind != entity::Kind::namespace_entity &&
            used_name.enclosing &&
            entity_table[used_name.enclosing].kind ==
                entity::Kind::class_type &&
            !accessible(r.entity))
            return ill_formed_at_token(t,
                                       "a private or protected member's name "
                                       "can be used only by members and "
                                       "friends of the class in which it is "
                                       "declared",
                                       "class.access");
        VTRY(defined, define_member_enumeration(e));
        scope.entity = e;
        scope.global = false;
        qualified = true;
    }
    if (!qualified)
        return not_supported_because(
            n, "basic.lookup.qual",
            "a nested-name-specifier with no named part");
    return scope;
}

/* c, a class template's specialization, has no definition to instantiate:
   neither its template nor a partial or explicit specialization matching
   it defines a class-specifier ([temp.class.spec.match]) */
bool semantic_analysis::undefined_specialization(entity_index c) const
{
    const entity &x = entity_table[c];
    if (x.kind != entity::Kind::class_type || !x.instantiation || x.defined ||
        x.details().size)
        return false;
    const instantiation_record &record = instantiations[x.instantiation];
    if (record.defining || record.lazy || record.has_failure ||
        record.pattern || record.unmatched)
        return false;
    template_ref t = class_template_of(c);
    if (!t)
        return false;
    return !function_templates[t].definition;
}

} // namespace cplusplus
