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
#include "common/attributes.h"
#include "../../cplusplus-internal.h"
#include "frontend/cplusplus/sema.h"

namespace cplusplus
{

bool SemanticAnalysis::is_namespace(Optional<sema::Declared> s) const
{
    return !s || s->entity().kind == Entity::Kind::NamespaceEntity;
}

bool SemanticAnalysis::declared_in_scope_of(sema::Declared e,
                                            sema::Scope scope) const
{
    sema::Scope home = e.enclosing();
    while (home != scope && !home.is_global() &&
           home.declared().entity().inline_)
        home = home.parent();
    return home == scope;
}

/* [namespace.udir]/2: "During unqualified name lookup, the names appear as
   if they were declared in the nearest enclosing namespace which contains
   both the using-directive and the nominated namespace." */
sema::Scope SemanticAnalysis::common_namespace(sema::Scope a,
                                               sema::Scope b) const
{
    while (!a.encloses(b))
        a = a.parent();
    return a;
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
VNOINLINE Optional<sema::Declared>
SemanticAnalysis::using_hidden_type_of(sema::Scope scope, uint32_t name) const
{
    const size_t at_scope = scope.index().index();
    if (at_scope >= using_hidden_latest.size())
        return {};
    /* the latest of the name wins */
    for (uint32_t i = using_hidden_latest[at_scope]; i;
         i = using_hidden_types[i - 1].previous_in_scope)
        if (using_hidden_types[i - 1].name == name)
            return using_hidden_types[i - 1].hidden;
    return {};
}

void SemanticAnalysis::hide_type_by_using(sema::Scope scope, uint32_t name,
                                          sema::Declared hidden)
{
    const size_t at_scope = scope.index().index();
    uint32_t latest = 0;
    if (at_scope < using_hidden_latest.size())
        latest = using_hidden_latest[at_scope];
    using_hidden_types.append({.scope = scope,
                               .hidden = hidden,
                               .name = name,
                               .previous_in_scope = latest});
    if (using_hidden_latest.size() <= at_scope)
        using_hidden_latest.resize_zeroed(at_scope + 1);
    using_hidden_latest[at_scope] = using_hidden_types.size();
}

Optional<sema::Declared>
SemanticAnalysis::declared_in(sema::Scope scope, uint32_t name,
                              LookupFilter filter) const
{
    Optional<sema::Declared> found = scope.bound(name);
    /* [temp.variadic]/7: in a pack expansion's pattern analysed for one
       element, a pack's name is that element (variadic-template.cpp) */
    if (found && expanding && found->entity().kind == Entity::Kind::Pack &&
        expansion_element < found->entity().member_count)
        found = declared_or_none(
            pack_elements[found->entity().value + expansion_element]);
    if (!found || filter == LookupFilter::Any)
        return found;
    const sema::Declared e = found.value();
    /* (a function template's held name hiding a class, cwg110: the
       lookups that ignore non-type names find the class) */
    if (e.entity().kind == Entity::Kind::None) {
        if ((filter == LookupFilter::Types || filter == LookupFilter::Scopes) &&
            e.entity().details().hidden_type && names_function_template(e))
            return declared_or_none(e.entity().details().hidden_type);
        return e;
    }
    const Entity::Kind kind = e.entity().kind;
    const bool is_type = kind == Entity::Kind::ClassType ||
                         kind == Entity::Kind::Enumeration ||
                         kind == Entity::Kind::TypedefName;
    const bool is_namespace_name = kind == Entity::Kind::NamespaceEntity;
    Optional<sema::Declared> hidden =
        declared_or_none(e.entity().details().hidden_type);
    if (!hidden && !is_type && !is_namespace_name)
        hidden = using_hidden_type_of(scope, name);
    switch (filter) {
    case LookupFilter::Types:
        if (is_type)
            return e;
        return hidden;
    case LookupFilter::Scopes:
        if (is_type || is_namespace_name)
            return e;
        return hidden;
    case LookupFilter::Namespaces:
        if (is_namespace_name)
            return e;
        return {};
    default:
        return e;
    }
}

const char *
SemanticAnalysis::unknown_name_subclause(const LookupResult &r,
                                         const char *otherwise) const
{
    if (!r.unknown_entity && r.unknown_because[0])
        return r.unknown_because;
    return unknown_name_subclause(r.unknown_entity, otherwise);
}

const char *
SemanticAnalysis::unknown_name_subclause(Optional<sema::Declared> e,
                                         const char *otherwise) const
{
    /* a name a refused declaration held: that declaration's reason (a
       use of it must not hide it), else, for a template's name, [temp.names]/1: "A
       template specialization ... can be referred to by a template-id" */
    if (e && e->entity().details().held_because[0])
        return e->entity().details().held_because;
    if (e && e->entity().held_by_template)
        return "temp.names";
    return otherwise;
}

void SemanticAnalysis::note_held(sema::Declared e)
{
    held_pending.append(e);
    /* a local declaration refused inside a body: the names after it need
       the reason now, not when the whole declaration ends */
    if (!e.entity().details().held_because[0] &&
        unsupported.size() > declaration_refusals)
        declaration_of(e).declare_held_because(
            unsupported[declaration_refusals].subclause);
}

/* scope's names are not all known from now on, for the reason the
   declaration being analysed is refused for */
void SemanticAnalysis::note_unknown_scope(sema::Scope scope)
{
    unknown_scopes_pending.append(scope);
    if (unsupported.size() > declaration_refusals)
        declaration_of(scope).declare_unknown_names(
            unsupported[declaration_refusals].subclause);
    else
        declaration_of(scope).declare_unknown_names("");
}

/* a name that the member function templates, or the constructor
   templates, of scope hold: no entity of its own kind ([temp.over]/1),
   noted for the declaration analysed */
sema::DeclaredDeclaration SemanticAnalysis::make_held_name(uint32_t name,
                                                           sema::Scope scope)
{
    const sema::DeclaredDeclaration held = new_held_name(name, scope);
    held.declare_held_by_template();
    note_held(held);
    return held;
}

/* a name that is not known, and the subclause whose rules would tell
   (the first reason stays) */
void SemanticAnalysis::mark_unknown(LookupResult &r, const char *because,
                                    EntityDetails::HeldCause by) const
{
    r.unknown = true;
    if (!r.unknown_because[0]) {
        r.unknown_because = because;
        r.unknown_by = by;
    }
}

/* why a scope's names are not all known: the refusal of the declaration
   that made them so, else the using-directive's */
const char *SemanticAnalysis::unknown_scope_subclause(sema::Scope s) const
{
    if (s.entity().details().unknown_because[0])
        return s.entity().details().unknown_because;
    return "namespace.udir";
}

/* the functions of e's overload chain are declared after the template
   being instantiated */
bool SemanticAnalysis::all_past_horizon(sema::Declared e) const
{
    for (sema::Declared o : overloads_of(e)) {
        DeclarationIndex d = declared_of(o).entity().first_declaration;
        if (declared_of(o).entity().kind != Entity::Kind::Function || !d ||
            declared_of(o).declaration_node(d).first_token() <= lookup_horizon)
            return false;
    }
    return true;
}

/* the first token of e's first declaration (an alias template's name is
   held by an entity that has its template's alone); 0 if neither */
TokenIndex SemanticAnalysis::declaring_token(sema::Declared e) const
{
    if (DeclarationIndex d = e.entity().first_declaration)
        return e.declaration_node(d).first_token();
    if (TemplateRef a = alias_template_of(e))
        return function_templates[a].declaration.first_token();
    return 0;
}

bool SemanticAnalysis::declared_around(sema::Scope space_scope,
                                       uint32_t name) const
{
    sema::Scope space = space_scope;
    while (space != global_scope()) {
        space = declaring_scope(space);
        const Optional<sema::Declared> e = space.find(name, LookupFilter::Any);
        /* (one the definition's lookup sees) */
        if (e && !all_past_horizon(e.value()))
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
bool SemanticAnalysis::named_by_elaborated_specifier(uint32_t name,
                                                     TokenIndex end) const
{
    /* OPTIMIZATION: the tokens are scanned once, as far as asked */
    for (TokenIndex t = elaborated_scanned; t + 2 < end; t++) {
        elaborated_scanned = t + 1;
        if (tokens[t].kind != TokenKind::Keyword)
            continue;
        StandardKeyword key = syntax_parser.keyword_of(tokens[t]);
        if (key != StandardKeyword::Class && key != StandardKeyword::Struct &&
            key != StandardKeyword::Union)
            continue;
        TokenIndex id = t + 1;
        if (tokens[id].kind != TokenKind::Identifier)
            continue;
        TokenIndex next = id + 1;
        if (tokens[next].kind != TokenKind::OperatorOrPunctuator)
            continue;
        switch (preprocessing_op_or_punc_primary(tokens[next].op_or_punc)) {
        case PreprocessingOpOrPunc::Ampersand:
        case PreprocessingOpOrPunc::AmpersandAmpersand:
        case PreprocessingOpOrPunc::Star:
        case PreprocessingOpOrPunc::RightParenthesis: {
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

void SemanticAnalysis::found_also(LookupResult &r, sema::Declared e,
                                  sema::Scope in) const
{
    if (e.entity().kind == Entity::Kind::None) {
        r.unknown = true;
        if (!r.unknown_entity) {
            r.unknown_entity = e;
            r.unknown_by = e.entity().details().held_by;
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
        if (r.entity->names_type() && e.names_type() &&
            r.entity->entity().type == e.entity().type) {
            if (r.entity->entity().kind == Entity::Kind::TypedefName &&
                e.entity().kind != Entity::Kind::TypedefName) {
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
    if (r.entity->entity().kind == Entity::Kind::Function &&
        e.entity().kind == Entity::Kind::Function)
        mark_unknown(r, "namespace.udir");
    else
        r.ambiguous = true;
}

namespace
{

/* a namespace a using-directive made visible, and the namespace its names
   appear in ([namespace.udir]/2) */
struct VisibleNamespace {
    sema::Scope nominated;
    sema::Scope appears_in;
};

} // namespace

/* the entity the member definition being analysed binds to name as its
   template parameter, where class s's scope is searched; none if there is
   none.  A member of the class of that name hides it ([temp.local]/7). */
Optional<sema::Declared>
SemanticAnalysis::renamed_parameter(Optional<sema::Class> s_class,
                                    uint32_t name, LookupFilter filter) const
{
    if (!s_class)
        return none_value;
    const sema::Class s = s_class.value();
    renamed_by_class.update(
        renamed_member_definitions,
        [](const RenamedMemberDefinition &d) { return d.member_of; });
    for (uint32_t r = renamed_by_class.first(s.index()); r;
         r = renamed_by_class.after(r)) {
        const RenamedMemberDefinition &d = renamed_member_definitions[r - 1];
        /* (the current declaration is the definition, its
           template-declaration or a part of it) */
        if (d.member_of != s.index() ||
            current_declaration.first_token() >= d.definition.end_token() ||
            current_declaration.end_token() <= d.definition.first_token())
            continue;
        const Optional<sema::Declared> own =
            scope_at(d.names).find(name, filter);
        if (!own)
            continue;
        bool class_parameter = false;
        for (uint32_t i = 0; i < d.parameter_count; i++)
            if (template_parameter_entities[d.class_parameters + i]
                    .value()
                    .name() == name)
                class_parameter = true;
        if (class_parameter || !scope_at(s.index()).bound(name))
            return own;
    }
    return {};
}

/* whether some declaration of the entity is in a header the unit has
   included, or in no header of the prefix at all */
bool SemanticAnalysis::declaration_visible(sema::Declared declared) const
{
    DeclarationIndex d = declared.entity().first_declaration;
    if (!d)
        return true;
    for (; d; d = declared.next_declaration(d)) {
        SyntaxRef node = declared.declaration_node(d);
        if (!node ||
            !tokens.pp.hidden(tokens[tree[node.index()].first_token].location))
            return true;
    }
    bool redeclared_in_file = false;
    for (const Redeclaration &again : redeclarations)
        if (again.entity == declared && !tokens.pp.hidden(again.location))
            redeclared_in_file = true;
    return redeclared_in_file;
}

/* what is analysed now is in a header the unit does not include (an inline
   body of the prefix, analysed late): its uses are not the file's */
bool SemanticAnalysis::in_hidden_code() const
{
    return current_declaration &&
           tokens.pp.hidden(
               tokens[tree[current_declaration.index()].first_token].location);
}

void SemanticAnalysis::note_hidden(Optional<sema::Declared> e) const
{
    if (in_hidden_code())
        return;
    uint32_t name = 0;
    if (e)
        name = e->entity().name;
    if (!name) {
        tokens.pp.note_hidden_use("an unnamed entity", 17);
        return;
    }
    size_t length = 0;
    const char *spelling =
        tokens.pp.files.identifiers.spelling(name - 1, &length);
    tokens.pp.note_hidden_use(spelling, length);
}

/* a name found: some overload of it must be visible.  (A lookup an
   instantiation or the unit's end makes is not the file's; an operator's
   candidates are every one declared: what is chosen is checked, note_use) */
void SemanticAnalysis::note_binding(
    Optional<sema::Declared> found, uint32_t name,
    Optional<sema::Declared> from_declared) const
{
    /* found where it is declared (or through an inline or unnamed
       namespace): no using brought it */
    Optional<sema::Declared> home;
    if (found)
        home = declared_or_none(found->entity().enclosing);
    if (!is_namespace(home))
        return;
    for (Optional<sema::Declared> h = home;;
         h = declared_or_none(h.value().entity().enclosing)) {
        for (Optional<sema::Declared> s = from_declared;;
             s = declared_or_none(lexical_parent(s.value()))) {
            if (s == h)
                return;
            if (!s)
                break;
        }
        if (!h || (!h.value().entity().inline_ && h.value().entity().name))
            break;
    }
    bool brought = false;
    for (const UsingSite &u : using_sites) {
        if (u.name != name)
            continue;
        if (!tokens.pp.hidden(u.location))
            return;
        brought = true;
    }
    for (const UsingDirectiveRecord &u : using_directives) {
        if (u.nominated != index_of(home) || !u.at)
            continue;
        if (!tokens.pp.hidden(tokens[u.at].location))
            return;
        brought = true;
    }
    if (brought) {
        size_t length = 0;
        const char *spelling =
            tokens.pp.files.identifiers.spelling(name - 1, &length);
        tokens.pp.note_hidden_use(spelling, length);
    }
}

void SemanticAnalysis::note_visibility(Optional<sema::Declared> found,
                                       uint32_t name,
                                       Optional<sema::Declared> from) const
{
    if (!found || index_of(found).index() >= prefix_entities ||
        !tokens.pp.hides() || instantiation_depth || finishing || querying)
        return;
    for (sema::Declared e : overloads_of(index_of(found)))
        if (declaration_visible(e)) {
            if (!in_hidden_code())
                note_binding(found, name, from);
            return;
        }
    size_t length = 0;
    const char *spelling =
        tokens.pp.files.identifiers.spelling(name - 1, &length);
    /* an operator's name, not an identifier that begins like one */
    bool operator_name =
        length > 8 && !memcmp(spelling, "operator", 8) && spelling[8] != '_' &&
        !(spelling[8] >= '0' && spelling[8] <= '9') &&
        !((spelling[8] | 32) >= 'a' && (spelling[8] | 32) <= 'z');
    if (operator_name || in_hidden_code())
        return;
    tokens.pp.note_hidden_use(spelling, length);
}

/* a function chosen (by overload resolution, for an operator too): itself
   must be visible, not only some overload of its name */
void SemanticAnalysis::note_chosen(Optional<sema::Declared> e) const
{
    if (!e || !tokens.pp.hides())
        return;
    /* (in an instantiation, many of them ones the prefix began: a member
       is chosen among its class's, which no header adds to; a function
       that is no member, argument-dependent lookup's, is still checked) */
    if ((instantiation_depth || finishing) &&
        (e->enclosing().entity().kind == Entity::Kind::ClassType ||
         e->enclosing().entity().kind == Entity::Kind::TemplateSpecialization))
        return;
    /* (an explicit specialization the file does not include; a
       specialization the prefix itself made implicitly is declared where
       it was first wanted, which says nothing) */
    bool implicit = false;
    if (e->entity().instantiation && e->entity().kind == Entity::Kind::Function)
        implicit = !instantiations.at_index(e->entity().instantiation.index())
                        .explicit_specialization;
    if (!implicit && index_of(e).index() < prefix_entities &&
        !declaration_visible(e.value())) {
        note_hidden(e);
        return;
    }
    /* (a template's specialization: the template chosen) */
    if (e->entity().instantiation)
        if (Optional<sema::Declared> pattern =
                specialized_template(index_of(e)))
            e = pattern;
    if (index_of(e).index() < prefix_entities &&
        !declaration_visible(e.value()))
        note_hidden(e);
}

SemanticAnalysis::LookupResult
SemanticAnalysis::lookup_unqualified(uint32_t name, LookupFilter filter) const
{
    const QueryScope question(*this);
    LookupResult r = unqualified_found(name, filter);
    note_visibility(r.entity, name, declared_or_none(current_scope));
    return r;
}

SemanticAnalysis::LookupResult
SemanticAnalysis::lookup_qualified(sema::Scope scope, uint32_t name,
                                   LookupFilter filter) const
{
    const QueryScope question(*this);
    LookupResult r = qualified_found(scope, name, filter);
    note_visibility(r.entity, name, declared_or_none(scope));
    return r;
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
SemanticAnalysis::LookupResult
SemanticAnalysis::unqualified_found(uint32_t name, LookupFilter filter) const
{
    LookupResult r = lookup_unqualified_chain(name, filter);
    if (!r.entity && !r.unknown && !r.ambiguous && friend_lookup_class)
        return lookup_qualified(friend_lookup_class.value(), name, filter);
    return r;
}

SemanticAnalysis::LookupResult
SemanticAnalysis::lookup_unqualified_chain(uint32_t name,
                                           LookupFilter filter) const
{
    LookupResult r;
    bool dependent_base_passed = false;
    OwnedArray<VisibleNamespace> visible;
    /* [basic.scope.class]: in a member-specification, the names its
       members declared before */
    sema::Scope first = scope_at(current_scope);
    if ((is_namespace(declared_or_none(first)) ||
         (first == template_member_scope &&
          is_namespace(declared_or_none(first.entity().enclosing)))) &&
        defining_class)
        first = scope_of(defining_class);
    /* (a member class template's specialization, defined in its
       enclosing class's scope: the specialization's first) */
    for (sema::Scope s = scope_of(defining_class);
         s != global_scope() && !is_namespace(declared_or_none(first));
         s = s.parent())
        if (s.parent() == first) {
            first = scope_of(defining_class);
            break;
        }
    bool from_alias = false;
    for (sema::Scope s = first;; s = lexical_parent(declared_of(s))) {
        if (swap_hack_class && index_of(swap_hack_class) == s &&
            name == swap_hack_name && !is_namespace(declared_or_none(s)))
            continue;
        if (substituted_alias.scope && s == substituted_alias.scope)
            from_alias = true;
        bool locus = from_alias && s == substituted_alias.owner;
        /* OPTIMIZATION: the closure of the first scope with directives,
           once per scope, horizon and number of directives */
        bool closure_cached = false;
        bool store_closure = false;
        if (s.entity().has_using_directive && visible.empty()) {
            DirectiveClosure &c = directive_closures[s.index().index() & 63];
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
        if (s.entity().has_using_directive && !closure_cached) {
            sema::Scope from = s.innermost_namespace();
            /* the directives of s, and of each namespace they nominate
               (visible grows as they are added) */
            size_t next = visible.size();
            using_directives_by_scope.update(
                using_directives,
                [](const UsingDirectiveRecord &u) { return u.scope.index(); });
            for (uint32_t i = using_directives_by_scope.first(s.index()); i;
                 i = using_directives_by_scope.after(i)) {
                const UsingDirectiveRecord &u = using_directives[i - 1];
                /* (a block's directive is the body's own, in an
                   instantiation analysed with the template's horizon:
                   libc++'s using namespace chrono; in
                   __convert_to_timespec) */
                if (lookup_horizon && u.at && u.at > lookup_horizon &&
                    is_namespace(declared_or_none(s)))
                    continue;
                visible.append(
                    {.nominated = u.nominated,
                     .appears_in = common_namespace(from, u.nominated)});
            }
            for (; next < visible.size(); next++) {
                sema::Scope n = visible[next].nominated;
                if (!n.entity().has_using_directive)
                    continue;
                for (uint32_t i = using_directives_by_scope.first(n.index()); i;
                     i = using_directives_by_scope.after(i)) {
                    const UsingDirectiveRecord &u = using_directives[i - 1];
                    if (lookup_horizon && u.at && u.at > lookup_horizon)
                        continue;
                    VisibleNamespace v = {
                        .nominated = u.nominated,
                        .appears_in = common_namespace(from, u.nominated)};
                    bool seen = false;
                    for (const VisibleNamespace &other : visible)
                        if (other.nominated == v.nominated &&
                            other.appears_in == v.appears_in)
                            seen = true;
                    if (!seen)
                        visible.append(v);
                }
            }
            if (store_closure) {
                DirectiveClosure &closure_store =
                    directive_closures[s.index().index() & 63];
                if (directive_closure_pool.size() > (1u << 20)) {
                    directive_closure_pool.resize(0);
                    for (DirectiveClosure &c : directive_closures)
                        c.directives = UINT32_MAX;
                }
                closure_store.scope = s;
                closure_store.horizon = lookup_horizon;
                closure_store.directives = using_directives.size();
                closure_store.first = directive_closure_pool.size();
                closure_store.count = visible.size();
                for (const VisibleNamespace &v : visible) {
                    directive_closure_pool.append(v.nominated);
                    directive_closure_pool.append(v.appears_in);
                }
            }
        }
        if (is_namespace(declared_or_none(s))) {
            Optional<sema::Declared> e = s.find(name, filter);
            /* (the alias's own name: an enclosing namespace's is meant;
               what else is declared after it is the horizon's) */
            if (e && locus &&
                declaring_token(e.value()) == substituted_alias.first)
                e = {};
            /* [temp.dep.candidate]/1: functions all declared after the
               template are not in its definition's lookup, which goes on
               to the enclosing namespaces when one declares the name */
            if (e && lookup_horizon && all_past_horizon(e.value()) &&
                declared_around(s, name)) {
                horizon_hidden++;
                e = {};
            }
            /* [basic.scope.pdecl]: a namespace first declared after the
               point of lookup is not there yet, the name goes on to the
               enclosing scopes (a body analysed at the end of the unit) */
            if (e && lookup_horizon &&
                e.value().entity().kind == Entity::Kind::NamespaceEntity &&
                declaring_token(e.value()) > lookup_horizon) {
                horizon_hidden++;
                e = {};
            }
            /* [basic.scope.pdecl]: a type name declared after the point of
               lookup is not there yet either; an enclosing namespace's
               declaration of the name is meant */
            bool past = false;
            if (e && lookup_horizon &&
                (e.value().entity().kind == Entity::Kind::TypedefName ||
                 e.value().entity().kind == Entity::Kind::ClassType)) {
                past = declaring_token(e.value()) > lookup_horizon;
                /* (a using-declaration's own place, not the class's) */
                if (!past && entity_table.bound_by_using(s, name))
                    for (const UsingTypeSite &u : using_type_sites)
                        if (u.scope == s && u.name == name &&
                            u.at > lookup_horizon)
                            past = true;
            }
            if (past) {
                /* (or the one a using-directive nominates there) */
                bool elsewhere = declared_around(s, name);
                for (const VisibleNamespace &v : visible)
                    if (v.appears_in == s && v.nominated.find(name, filter))
                        elsewhere = true;
                if (elsewhere) {
                    horizon_hidden++;
                    e = {};
                }
            }
            if (e)
                found_also(r, e.value(), s);
            if (e && collected_names)
                collected_names->append(e.value());
            for (const VisibleNamespace &v : visible) {
                if (v.appears_in != s)
                    continue;
                e = v.nominated.find(name, filter);
                /* [basic.scope.pdecl]: a type the nominated namespace
                   declares after the point of lookup is not there yet */
                if (e && lookup_horizon &&
                    e.value().entity().kind != Entity::Kind::Function &&
                    declaring_token(e.value()) > lookup_horizon)
                    e = {};
                /* [temp.res]: nor are functions it declares after the
                   template, when the name is declared without them */
                if (e && lookup_horizon && all_past_horizon(e.value()) &&
                    (r.entity || declared_around(s, name))) {
                    horizon_hidden++;
                    e = {};
                }
                if (e && collected_names)
                    collected_names->append(e.value());
                if (e)
                    found_also(r, e.value(), v.nominated);
                else if (v.nominated.entity().unknown_names)
                    mark_unknown(r,
                                 unknown_scope_subclause(scope_at(v.nominated)),
                                 v.nominated.entity().details().unknown_by);
            }
        } else if (s.entity().kind == Entity::Kind::ClassType) {
            if (const Optional<sema::Declared> own =
                    renamed_parameter(s.as_class(), name, filter)) {
                found_also(r, own.value(), s);
                break;
            }
            if (filter == LookupFilter::NonMembers) {
                if (r.unknown || r.ambiguous || s == global_scope())
                    break;
                continue;
            }
            /* [class.member.lookup]: a class scope's lookup includes its
               bases'; an ambiguous one finds nothing analysis uses */
            bool ambiguous = false;
            /* (the scope's own binding, a template-parameter's name
               included: [temp.local]) */
            require_complete(declared_or_none(s));
            Optional<sema::Declared> e = s.find(name, filter);
            Optional<sema::Scope> bound_in = {};
            Optional<sema::Scope> reachable_in = {};
            if (e)
                bound_in = s;
            else {
                const MemberFound base =
                    base_member_found(s.to_class(), name, ambiguous, filter);
                e = base.declared;
                bound_in = base.bound_in;
                reachable_in = base.reachable_in;
            }
            /* (a member alias template named as a template of an
               enclosing scope, or of a base, in its own type-id) */
            if (e && locus && e.value().enclosing() == s &&
                declaring_token(e.value()) >= substituted_alias.first) {
                const MemberFound base =
                    base_member_found(s.to_class(), name, ambiguous, filter);
                e = base.declared;
                bound_in = base.bound_in;
                reachable_in = base.reachable_in;
            }
            /* [temp.dep]/3: a dependent base is not examined in a template
               definition or its instantiation, but an explicit specialization
               of a member (specialized_member) is neither. */
            bool unknown = false;
            if ((e || ambiguous) && !specialized_member &&
                in_dependent_base_only(s.to_class(), name, unknown)) {
                e = {};
                ambiguous = false;
                /* (clang's -fms-compatibility finds a name
                   of a dependent base that nothing else declares: unknown
                   once no scope outside it has the name) */
                if (tokens.files.behavior.microsoft_compatibility)
                    dependent_base_passed = true;
            }
            if (unknown)
                mark_unknown(r, "temp.dep");
            /* (not when a dependent base, which this lookup does not
               examine, is among those that have the name: [temp.dep]/3) */
            if (ambiguous && !unknown &&
                proven_member_ambiguity(s.to_class(), name, filter)) {
                r.ambiguous = true;
                r.naming_class = declared_or_none(s);
            } else if (ambiguous)
                mark_unknown(r, "class.member.lookup");
            else if (e) {
                /* the class or base the member is declared in; an
                   injected-class-name ([class.pre]/2: this class's or a
                   base's) is in that class's own scope, not the namespace
                   the class is a member of */
                sema::Scope in = e.value().enclosing();
                if (e.value().entity().kind == Entity::Kind::ClassType &&
                    scope_at(e.value()).bound(name) == e)
                    in = scope_at(e.value());
                if (in.bound(name) == e)
                    e = in.find(name, filter);
                if (e && !r.entity) {
                    r.naming_class = declared_or_none(s);
                    r.bound_in = bound_in;
                    r.reachable_in = reachable_in;
                }
                if (e)
                    found_also(r, e.value(), in);
            }
        } else {
            const Optional<sema::Declared> e = s.find(name, filter);
            if (e)
                found_also(r, e.value(), s);
        }
        /* a scope with names analysis did not follow: one not found so
           far may be among them */
        if (!r.entity && s.entity().unknown_names)
            mark_unknown(r, unknown_scope_subclause(scope_at(s)),
                         s.entity().details().unknown_by);
        if (r.entity || r.unknown || r.ambiguous || s == global_scope())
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
    if (lookup_horizon && r.entity &&
        is_namespace(declared_or_none(r.found_in))) {
        bool late = false, early = false, functions = true;
        for (sema::Declared overload : overloads_of(index_of(r.entity))) {
            DeclarationIndex d =
                declared_of(overload).entity().first_declaration;
            if (d && declared_of(overload).declaration_node(d).first_token() >
                         lookup_horizon)
                late = true;
            else
                early = true;
            if (declared_of(overload).entity().kind != Entity::Kind::Function) {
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
        if (late && !early && !functions && r.entity &&
            r.entity->entity().kind == Entity::Kind::ClassType &&
            named_by_elaborated_specifier(name, lookup_horizon))
            late = false;
        /* ([basic.lookup.unqual]/1 as well for a variable declared after
           the template: boost::asio::require, an object, after the
           traits that call require(a, b) of dependent arguments) */
        const bool late_variable =
            late && !early && !functions && r.entity &&
            r.entity->entity().kind == Entity::Kind::Variable;
        if (late && !early && (functions || late_variable) && !outer &&
            !r.unknown && !r.ambiguous) {
            r.entity = {};
            r.found_in = scope_at(0);
            horizon_hidden++;
            /* (a variable named without a call is an error: [temp.res]/10) */
            r.declared_late = late_variable;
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
    if (r.entity && r.entity->entity().kind == Entity::Kind::Pack)
        mark_unknown(r, "temp.variadic");
    if (dependent_base_passed && !r.entity && !r.unknown && !r.ambiguous)
        mark_unknown(r, "temp.dep");
    if (r.unknown || r.ambiguous)
        r.entity = {};
    /* [temp.dep]: a template argument's name, or a member of the current
       instantiation found from its scope ([temp.dep.type]/1) */
    if (r.entity && (r.entity->entity().argument_bound ||
                     (r.found_in.entity().kind == Entity::Kind::ClassType &&
                      r.found_in.entity().instantiation))) {
        argument_named = true;
        argument_names_found++;
    }
    return r;
}

/* [basic.lookup.unqual]/1 for the callers that want one entity or none */
Optional<sema::Declared> SemanticAnalysis::lookup(uint32_t name) const
{
    return lookup_unqualified(name, LookupFilter::Any).entity;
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
SemanticAnalysis::LookupResult
SemanticAnalysis::lookup_in_namespace(sema::Scope n, uint32_t name,
                                      LookupFilter filter) const
{
    LookupResult r;
    OwnedArray<sema::Scope> searched;
    /* the namespaces whose S(N, m) is still to be added */
    OwnedArray<sema::Scope> work;
    work.append(n);
    while (!work.empty()) {
        sema::Scope x = work.back();
        work.resize(work.size() - 1);
        bool again = false;
        for (sema::Scope other : searched)
            if (other == x)
                again = true;
        if (again)
            continue;
        /* x and its inline namespace set */
        size_t first = searched.size();
        searched.append(x);
        for (size_t i = first; i < searched.size(); i++) {
            sema::Scope y = searched[i];
            if (!y.entity().has_using_directive)
                continue;
            for (const UsingDirectiveRecord &u : using_directives) {
                const Entity &nominated = u.nominated.entity();
                if (u.scope != y || !nominated.inline_ ||
                    nominated.enclosing != y)
                    continue;
                bool seen = false;
                for (sema::Scope other : searched)
                    if (other == u.nominated)
                        seen = true;
                if (!seen)
                    searched.append(u.nominated);
            }
        }
        bool found = false;
        for (size_t i = first; i < searched.size(); i++) {
            const Optional<sema::Declared> e = searched[i].find(name, filter);
            if (!e) {
                if (searched[i].entity().unknown_names)
                    mark_unknown(r,
                                 unknown_scope_subclause(scope_at(searched[i])),
                                 searched[i].entity().details().unknown_by);
                continue;
            }
            found_also(r, e.value(), searched[i]);
            if (collected_names)
                collected_names->append(e.value());
            found = true;
        }
        if (found)
            continue;
        for (size_t i = first; i < searched.size(); i++) {
            sema::Scope y = searched[i];
            if (!y.entity().has_using_directive)
                continue;
            for (const UsingDirectiveRecord &u : using_directives)
                if (u.scope == y)
                    work.append(u.nominated);
        }
    }
    if (r.unknown || r.ambiguous)
        r.entity = {};
    return r;
}

/*
 * [class.member.lookup]/7: "If it is an invalid set, the program is
 * ill-formed": the lookup of name in class c, ambiguous by
 * base_member_lookup, is when the declarations are different entities
 * analysis knows, and the lookup takes every declaration (/4: another
 * construct's lookup ignores some kinds)
 */
bool SemanticAnalysis::proven_member_ambiguity(sema::Class c, uint32_t name,
                                               LookupFilter filter) const
{
    if (filter != LookupFilter::Any && filter != LookupFilter::Types)
        return false;
    bool proven = false;
    if (dominant_member(c, name, proven, filter))
        return false;
    return proven;
}

AnalysisResult SemanticAnalysis::ambiguous_member_name(TokenIndex t)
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
SemanticAnalysis::LookupResult
SemanticAnalysis::qualified_found(sema::Scope scope, uint32_t name,
                                  LookupFilter filter) const
{
    if (is_namespace(declared_or_none(scope)))
        return lookup_in_namespace(scope, name, filter);
    LookupResult r;
    if (scope.entity().kind == Entity::Kind::ClassType) {
        bool ambiguous = false;
        const sema::Class scope_class = scope.to_class();
        const MemberFound member =
            class_member_found(scope_class, name, ambiguous, filter);
        Optional<sema::Declared> e = member.declared;
        if (ambiguous && proven_member_ambiguity(scope_class, name, filter)) {
            r.ambiguous = true;
            r.naming_class = declared_or_none(scope);
            return r;
        }
        if (ambiguous) {
            mark_unknown(r, "class.member.lookup");
            return r;
        }
        if (!e && filter != LookupFilter::Namespaces &&
            filter != LookupFilter::NonMembers) {
            /* [class.pre]/2: the injected-class-name is a member of its
               class, so of a class derived from it: the entity table has
               no entry for it, the class is it ([class.qual]/2: before a
               :: it names the class, not the constructor) */
            OwnedArray<sema::Class> work;
            work.append(scope_class);
            while (!e && !work.empty()) {
                const sema::Class c = work.back();
                work.resize(work.size() - 1);
                if (c.name() == name) {
                    e = sema::Declared(c);
                    break;
                }
                for (sema::Base base : c.bases())
                    work.append(base.cls());
            }
            if (e) {
                found_also(r, e.value(), e.value().enclosing());
                r.naming_class = declared_or_none(scope);
                return r;
            }
        }
        if (!e)
            return r;
        const sema::Scope in = e.value().enclosing();
        if (in.bound(name) == e)
            e = in.find(name, filter);
        if (e) {
            found_also(r, e.value(), in);
            r.bound_in = member.bound_in;
            r.reachable_in = member.reachable_in;
        }
    } else {
        const Optional<sema::Declared> e = scope.find(name, filter);
        if (e)
            found_also(r, e.value(), scope);
    }
    if (r.unknown || r.ambiguous)
        r.entity = {};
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
bool SemanticAnalysis::associated_with(QualifiedType t,
                                       OwnedArray<sema::Class> &classes,
                                       OwnedArray<sema::Scope> &namespaces,
                                       bool complete) const
{
    const struct Type &record = type_table[t.unqualified()];
    switch (record.kind) {
    case Type::Kind::ClassType: {
        const Optional<sema::Class> c_class = class_or_none(t);
        if (!c_class)
            return false;
        const sema::Class c = c_class.value();
        /* ([temp.inst]/1: its bases and friends are those of the specialization
           once defined: one named where no complete type was needed is
           defined now) */
        /* (a question: -fcxx-prefix-checked) */
        if (complete) {
            const QueryScope question(*this);
            require_complete(c);
        }
        /* "if T is a class template specialization", also the entities
           associated with its template type arguments, and the templates
           and their classes or namespaces given as template template
           arguments (once: a class already met has them) */
        bool first_time = true;
        for (sema::Class other : classes)
            if (other == c)
                first_time = false;
        if (first_time && c.instantiated()) {
            classes.append(c);
            namespaces.append_unique(c.enclosing().innermost_namespace());
            for (uint32_t i = 0; i < specialization_argument_count(c); i++) {
                uint32_t pack = specialization_pack(c, i);
                uint32_t first = 0, end = 1;
                if (pack) {
                    first = 1;
                    end = pack;
                }
                for (uint32_t k = first; k < end; k++) {
                    const TemplateArgument a =
                        specialization_template_argument(c, i, k);
                    if (a.kind == TemplateArgument::KindT::Type) {
                        /* (one analysis cannot follow adds nothing) */
                        associated_with(a.type, classes, namespaces, false);
                    } else if (a.kind ==
                               TemplateArgument::KindT::TemplateName) {
                        const Optional<sema::Declared> named =
                            declared_in_field(a.value);
                        /* (T::template TT, dependent: names no entity yet) */
                        if (!named)
                            continue;
                        const sema::Scope in = named.value().enclosing();
                        if (in.class_scope())
                            classes.append(in.to_class());
                        namespaces.append_unique(in.innermost_namespace());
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
        OwnedArray<sema::Class> work, walked;
        work.append(c);
        while (!work.empty()) {
            const sema::Class walked_class = work.back();
            work.resize(work.size() - 1);
            bool again = false;
            for (sema::Class other : walked)
                if (other == walked_class)
                    again = true;
            if (again)
                continue;
            /* (a specialization whose instantiation failed is no class
               analysis can follow) */
            if (walked_class.entity().kind != Entity::Kind::ClassType)
                return false;
            walked.append(walked_class);
            bool seen = false;
            for (sema::Class other : classes)
                if (other == walked_class)
                    seen = true;
            if (!seen)
                classes.append(walked_class);
            namespaces.append_unique(
                declaring_scope(walked_class).innermost_namespace());
            for (sema::Base base_index : walked_class.bases()) {
                const Optional<sema::Class> base_class =
                    class_or_none(base_index.type());
                if (!base_class)
                    return false;
                work.append(base_class.value());
            }
        }
        /* "the class of which it is a member, if any" */
        sema::Scope outer = c.enclosing();
        if (outer.class_scope()) {
            const sema::Class outer_class = outer.to_class();
            bool seen = false;
            for (sema::Class other : classes)
                if (other == outer_class)
                    seen = true;
            if (!seen)
                classes.append(outer_class);
            namespaces.append_unique(
                declaring_scope(outer).innermost_namespace());
        }
        return true;
    }
    case Type::Kind::Enumeration: {
        sema::Scope e = scope_at(record.entity);
        if (e.entity().kind != Entity::Kind::Enumeration)
            return false;
        namespaces.append_unique(declaring_scope(e).innermost_namespace());
        /* "and, if it is a class member, the member's class": its hidden
           friends are found (/4.3) */
        sema::Scope outer = declaring_scope(e);
        if (outer.class_scope()) {
            const sema::Class outer_class = outer.to_class();
            bool seen = false;
            for (sema::Class other : classes)
                if (other == outer_class)
                    seen = true;
            if (!seen)
                classes.append(outer_class);
        }
        return true;
    }
    case Type::Kind::Pointer:
    case Type::Kind::Array:
    case Type::Kind::LvalueReference:
    case Type::Kind::RvalueReference:
    case Type::Kind::BlockPointer:
        return associated_with(record.operand, classes, namespaces, complete);
    case Type::Kind::Function: {
        CheckedSpan<const QualifiedType> parameters =
            type_table.parameters(t.unqualified());
        for (uint32_t i = 0; i < record.parameter_count; i++)
            if (!parameter_repeats(parameters, i) &&
                !associated_with(parameters[i], classes, namespaces, complete))
                return false;
        return associated_with(record.operand, classes, namespaces, complete);
    }
    case Type::Kind::PointerToMember: {
        /* (a class not known yet is entity 0, whose type is none) */
        QualifiedType member_class;
        if (record.entity)
            member_class = declared_of(record.entity).entity().type;
        if (!associated_with(member_class, classes, namespaces, complete))
            return false;
        return associated_with(record.operand, classes, namespaces, complete);
    }
    default:
        return true;
    }
}

/* [basic.lookup.argdep]/2's associated entities and namespaces of the
   arguments' types: "If an associated namespace is an inline namespace,
   its enclosing namespace is also included in the set. If an associated
   namespace directly contains inline namespaces, those inline namespaces
   are also included in the set." */
bool SemanticAnalysis::associated_namespaces(
    const OwnedArray<QualifiedType> &arguments,
    OwnedArray<sema::Class> &classes, OwnedArray<sema::Scope> &namespaces) const
{
    for (QualifiedType t : arguments)
        if (!associated_with(t, classes, namespaces))
            return false;
    /* the namespaces grow as inline namespaces and their enclosing ones
       are added */
    for (size_t i = 0; i < namespaces.size(); i++) {
        sema::Scope n = namespaces[i];
        if (n != global_scope() && n.entity().inline_)
            namespaces.append_unique(declaring_scope(n));
        if (!n.entity().has_using_directive)
            continue;
        for (const UsingDirectiveRecord &u : using_directives)
            if (u.scope == n && u.nominated.entity().inline_ &&
                u.nominated.entity().enclosing == n)
                namespaces.append_unique(u.nominated);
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
bool SemanticAnalysis::argument_dependent_lookup(
    uint32_t name, const OwnedArray<QualifiedType> &arguments,
    OwnedArray<sema::Function> &found, Optional<sema::Declared> known_declared,
    Optional<OwnedArray<sema::Declared> &> templates,
    Optional<Optional<sema::Declared> &> held_by) const
{
    OwnedArray<sema::Class> classes;
    OwnedArray<sema::Scope> namespaces;
    if (!associated_namespaces(arguments, classes, namespaces))
        return false;
    for (sema::Scope n : namespaces) {
        if (record_searches)
            note_search(n, name);
        const Optional<sema::Declared> e = n.bound(name);
        if (!e && n.entity().unknown_names)
            return false;
        /* (a name analysis holds: the one the caller found already, a
           function template's, is no other) */
        if (!e || e == known_declared)
            continue;
        if (e.value().entity().kind == Entity::Kind::None) {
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
            for (sema::Declared other : templates.value())
                if (other == e.value())
                    listed = true;
            if (!listed)
                templates.value().append(e.value());
            continue;
        }
        if (e.value().entity().kind != Entity::Kind::Function)
            continue;
        bool seen = false;
        for (sema::Function other : found)
            if (other == e.value())
                seen = true;
        if (!seen)
            found.append(function_of(e.value()));
    }
    /* /4.3: the friend functions of the associated classes not declared
       in their namespaces */
    /* (the associated classes' friends by the index of them by granting
       class, in declaration order: a scan of every friend was 4% of a V8
       TU's analysis) */
    friends_by_granting.update(
        friends, [](const FriendRecord &f) { return f.granting.index(); });
    OwnedArray<uint32_t> granted;
    for (sema::Class k : classes)
        for (uint32_t i = friends_by_granting.first(k.index()); i;
             i = friends_by_granting.after(i))
            granted.append(i);
    std::sort(granted.begin(), granted.begin() + granted.size(),
              [](uint32_t a, uint32_t b) { return a < b; });
    for (size_t g = 0; g < granted.size(); g++) {
        if (g && granted[g] == granted[g - 1])
            continue;
        const FriendRecord &f = friends[granted[g] - 1];
        const Optional<sema::Declared> friend_declared = f.befriended;
        if (!friend_declared ||
            friend_declared.value().entity().kind != Entity::Kind::Function ||
            friend_declared.value().entity().name != name)
            continue;
        const sema::Declared e = friend_declared.value();
        bool visible = false;
        for (sema::Scope n : namespaces)
            if (n == e.entity().enclosing)
                visible = true;
        if (!visible)
            continue;
        for (sema::Declared o :
             overloads_of(scope_at(e.entity().enclosing).bound(name)))
            if (o == e)
                visible = false;
        for (sema::Function other : found)
            if (other == e)
                visible = false;
        if (visible)
            found.append(function_of(e));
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
Analysed<SemanticAnalysis::NominatedScope>
SemanticAnalysis::nested_name_specifier(NestedNameSpecifier n,
                                        bool dependent_allowed,
                                        bool member_pointer,
                                        Optional<sema::Scope> object_class)
{
    bool qualified = false;
    NominatedScope scope;
    size_t part_count = 0;
    for (auto counted : n.parts()) {
        (void)counted;
        part_count++;
    }
    size_t part_index = 0;
    size_t position = 0;
    /* only this specifier's own last component may be a scalar: not the
       analyses it starts (alias expansion, typename-specifiers) */
    bool scalar_allowed = scalar_qualifier_allowed;
    scalar_qualifier_allowed = false;
    if (n.global()) {
        scope.global = true;
        qualified = true;
    }
    for (auto part : n.parts()) {
        bool final_part = ++position == part_count;
        if (scope.scalar)
            return ill_formed(n,
                              "a nested-name-specifier component before :: "
                              "shall name a namespace, class, enumeration or "
                              "dependent type",
                              "basic.lookup.qual");
        /* [dcl.mptr]/2: the class of a pointer to member may be incomplete:
           only its name is looked up, not its members ([basic.lookup.qual]/1) */
        bool incomplete_allowed = member_pointer && ++part_index == part_count;
        /* [temp.names]/4: template before a simple-template-id after a
           nested-name-specifier */
        /* (in a class member access, x.template W<int>::m, a member
           template of the object's class, where the first name is looked
           up, [basic.lookup.classref]/4) */
        if (part.has_template && !qualified && object_class &&
            object_class.value().entity().kind == Entity::Kind::ClassType) {
            scope.entity = object_class.value();
            qualified = true;
        }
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
            if (part.name.is(SyntaxKind::SimpleTemplateId)) {
                /* (the qualifier before it, element 0, which the mangler
                   writes as the prefix: Q::template X<A>::) */
                OwnedArray<WrittenBinding> qualifier;
                WrittenBinding b;
                b.cast = SyntaxRef(n).index().index();
                b.element = 0;
                b.type = QualifiedType::make(scope.dependent, cv_none);
                qualifier.append(b);
                scope.dependent = dependent_written_type(n, false, qualifier);
                break;
            }
            if (!part.name.is_identifier() || !part.scoped)
                return not_supported_because(
                    n, "temp.res",
                    "a dependent nested-name-specifier part that is no plain "
                    "name");
            scope.dependent = dependent_member_type(
                scope.dependent, tokens.identifier(part.name.token()));
            continue;
        }
        bool template_id =
            part.name.is(SyntaxKind::SimpleTemplateId) && part.scoped;
        bool decltype_specifier = part.name.is(SyntaxKind::DecltypeSpecifier) &&
                                  part.scoped && !part.has_template;
        if (template_id || decltype_specifier) {
            TypeIndex named = 0;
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
                AnalysisResult r = template_type(part.name, scope.entity,
                                                 qualified, named, ignored_cv);
                nested_template_id = false;
                require_complete_class--;
                declaring_specializations = declaring;
                if (r != AnalysisResult::WellFormed)
                    return r;
            } else {
                /* [expr.prim.id.qual]/1: decltype-specifier ::
                   ([basic.lookup.qual]/1: not looked up as a name) */
                QualifiedType decltype_named;
                VTRY(dr, decltype_type(part.name, decltype_named));
                named = decltype_named.unqualified();
            }
            /* a copy: require_complete below can grow type_table */
            const struct Type st = type_table[named];
            /* ... or a dependent type of another kind, an array whose
               bound is value-dependent ([temp.dep.type]/9.6): its members
               are not known before instantiation */
            if (dependent_allowed &&
                (st.kind == Type::Kind::Dependent ||
                 (st.kind == Type::Kind::Array &&
                  depends_on_template_parameter(
                      QualifiedType::make(named, cv_none))))) {
                /* (::X<A> is not looked up here: it stays unbound) */
                scope.entity = {};
                scope.global = false;
                scope.dependent = named;
                qualified = true;
                continue;
            }
            /* [class.qual], [expr.prim.id.qual]/1: an enumeration's
               scope, its enumerators' names */
            if (st.kind == Type::Kind::Enumeration) {
                VTRY(defined,
                     define_member_enumeration(declared_of(st.entity)));
                scope.entity = scope_at(st.entity);
                scope.global = false;
                qualified = true;
                continue;
            }
            if (st.kind != Type::Kind::ClassType) {
                if (st.kind != Type::Kind::Dependent && scalar_allowed &&
                    final_part && template_id) {
                    scope.scalar = named;
                    continue;
                }
                if (st.kind != Type::Kind::Dependent)
                    return ill_formed(n,
                                      "a nested-name-specifier shall name a "
                                      "class, enumeration, or namespace",
                                      "basic.lookup.qual");
                return not_supported_because(n, "temp.res",
                                             "a nested-name-specifier naming a "
                                             "dependent type");
            }
            require_complete(declared_or_none(st.entity));
            const sema::Declared x_handle = declared_of(st.entity);
            const Entity &x = x_handle.entity();
            if (!incomplete_allowed &&
                !declared_of(st.entity).entity().details().size &&
                st.entity != scope_of(defining_class) && !x.defined) {
                /* a specialization of a class template that has no
                   definition for it (no primary definition, no matching
                   partial specialization) is incomplete: a name looked up
                   in it is not found ([impl.clang] "incomplete type named
                   in nested name specifier"); in a requires-expression's
                   substitution that is the requirement not satisfied
                   ([expr.prim.req]/5) */
                if (undefined_specialization(class_of(st.entity)))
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
            scope.entity = scope_at(st.entity);
            scope.global = false;
            qualified = true;
            continue;
        }
        if (!part.name.is_identifier() || !part.scoped) {
            /* [temp.names]: template before a simple-template-id */
            if (part.name.is(SyntaxKind::SimpleTemplateId))
                return not_supported_because(n, "temp.names",
                                             "a template-id in this position "
                                             "of a nested-name-specifier");
            return not_supported_because(
                n, "basic.lookup.qual",
                "a nested-name-specifier part that is not a plain name");
        }
        TokenIndex t = part.name.token();
        uint32_t name = tokens.identifier(t);
        LookupResult r;
        /* [expr.prim.id.qual]/2 with [basic.lookup.qual]/1: after an
           enumeration's nested-name-specifier only its enumerators are
           named, and an enumerator is no class, namespace or enumeration */
        if (qualified && !scope.entity.is_global() &&
            scope.entity.entity().kind == Entity::Kind::Enumeration)
            return ill_formed_at_token(t,
                                       "the name found before :: shall "
                                       "designate a namespace or a class, "
                                       "enumeration, or dependent type",
                                       "basic.lookup.qual");
        if (qualified) {
            r = lookup_qualified(scope.entity, name, LookupFilter::Scopes);
        } else {
            /* [basic.lookup.classref]/4: in a class member access the first
               name is looked up in the object's class first */
            if (object_class)
                r = lookup_qualified(object_class.value(), name,
                                     LookupFilter::Scopes);
            if (!r.entity && !r.ambiguous && !r.unknown)
                r = lookup_unqualified(name, LookupFilter::Scopes);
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
            /* [basic.lookup.unqual]: nothing declares the first name */
            /* (not in a class being defined, whose later members its
               exception specifications see) */
            /* (in an instantiation too, a class member access's first
               name that the complete object's class does not declare
               either, [basic.lookup.classref]/4) */
            bool object_complete =
                object_class &&
                object_class.value().entity().kind == Entity::Kind::ClassType &&
                object_class.value().entity().defined &&
                object_class.value().entity().details().size;
            if (!qualified && !r.unknown &&
                (!instantiation_depth || object_complete) && !defining_class &&
                !unparsed_may_declare_visible(name, {}))
                return ill_formed_at_token(t, "use of an undeclared identifier",
                                           "basic.lookup.unqual");
            AnalysisResult refused = not_supported(n, "basic.lookup.qual");
            name_lookup_detail(t, r);
            return refused;
        }
        EntityIndex e = index_of(r.entity);
        /* (the name found, a typedef-name's as written) */
        used(t, e);
        if (declared_of(e).entity().kind == Entity::Kind::TypedefName) {
            /* [dcl.typedef]/1: "a typedef-name is thus a synonym for another
               type" */
            const struct Type &named =
                type_table[declared_of(e).entity().type.unqualified()];
            /* a template-parameter: a dependent type ([temp.dep.type]/9),
               whose members are looked up per specialization */
            if (named.kind == Type::Kind::TemplateParameter ||
                named.kind == Type::Kind::Dependent) {
                if (!dependent_allowed)
                    return not_supported_because(
                        n, "temp.res",
                        "a dependent typedef-name in a nested-name-specifier "
                        "here");
                scope.entity = {};
                scope.global = false;
                scope.dependent = declared_of(e).entity().type.unqualified();
                qualified = true;
                continue;
            }
            if (named.kind != Type::Kind::ClassType &&
                named.kind != Type::Kind::Enumeration)
                return ill_formed_at_token(
                    t,
                    "the name found before :: shall designate a namespace "
                    "or a class, enumeration, or dependent type",
                    "basic.lookup.qual");
            /* [basic.lookup.qual]/1 of C++03: the name before :: is a class
               or a namespace; [ext:clang_later_edition_features] clang
               takes an enumeration named as written (a C++11 extension),
               but not one a template argument substitutes */
            if (named.kind == Type::Kind::Enumeration &&
                declared_of(e).entity().argument_bound &&
                tokens.files.behavior.edition < StandardEdition::Cplusplus11)
                return ill_formed_at_token(
                    t,
                    "before C++11 the name found before :: shall designate a "
                    "class or a namespace",
                    "basic.lookup.qual");
            e = named.entity;
        }
        if (declared_of(e).entity().kind == Entity::Kind::ClassType)
            require_complete(declared_or_none(e));
        if (declared_of(e).entity().kind == Entity::Kind::ClassType &&
            !declared_of(e).entity().details().size &&
            declared_of(e).entity().instantiation &&
            e != scope_of(defining_class) && !declared_of(e).entity().defined) {
            uint32_t k = declared_of(e).entity().instantiation.index();
            TemplateRef ct = instantiations.at_index(k)
                                 .template_entity.value()
                                 .entity()
                                 .template_record;
            if (ct && !instantiations.at_index(k).defining) {
                Optional<sema::Declared> done = declared_or_none(e);
                /* (a copy: instantiate_class may grow template_arguments) */
                OwnedArray<TemplateArgument> arguments;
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
        if (declared_of(e).entity().kind == Entity::Kind::ClassType &&
            !incomplete_allowed) {
            complete_instantiation(class_of(e));
            /* (one that waits for the class being defined, named in its
               member-specification: its members are needed now, [impl.clang] clang
               instantiates it here) */
            uint32_t record = declared_of(e).entity().instantiation.number();
            if (record && !declared_of(e).entity().defined &&
                !declared_of(e).entity().details().size &&
                !instantiations[InstantiationRef::from_number(record)]
                     .defining &&
                instantiations[InstantiationRef::from_number(record)]
                        .specialization == e) {
                Optional<sema::Declared> done = declared_or_none(e);
                VTRY(dr, define_class_outside(n, record - 1, done));
            }
            /* (a member class of a specialization naming the class being
               defined, base<D>::result in D: deferred with it, needed
               here) */
            if (!declared_of(e).entity().defined &&
                !declared_of(e).entity().details().size)
                define_deferred_member_class(class_of(e), true);
        }
        const sema::Declared x_handle = declared_of(e);
        const Entity &x = x_handle.entity();
        if (x.kind == Entity::Kind::ClassType) {
            /* [basic.lookup.qual]/1 with [class.qual]: the class's members
               are looked up, so it is complete or being defined */
            if (!incomplete_allowed &&
                !declared_of(e).entity().details().size &&
                e != scope_of(defining_class) && !x.defined) {
                /* [temp.deduct]/8: in a substitution, a member of a class
                   that is no specialization and has no definition is a
                   failure of deduction (a partial specialization's
                   enable_if_t<T::k> where T is only declared) */
                bool open = false;
                for (sema::Scope c = scope_of(defining_class);
                     c != global_scope(); c = c.parent())
                    if (c.index() == e)
                        open = true;
                /* (a member class is left refused: of a class template's
                   specialization its use is a hard error, [impl.clang]) */
                bool member = !x.enclosing.is_global() &&
                              declared_of(x.enclosing).entity().kind ==
                                  Entity::Kind::ClassType;
                if (substituting && !open && !member &&
                    !x.instantiation.number())
                    return AnalysisResult::IllFormed;
                /* [basic.lookup.qual]/1: a namespace-scope class only
                   declared so far has no members to find */
                if (!substituting && !instantiation_depth && !open && !member &&
                    !x.instantiation.number() &&
                    is_namespace(declared_or_none(x.enclosing)))
                    return ill_formed(n,
                                      "a class named before :: shall be "
                                      "complete: its members are looked up",
                                      "basic.lookup.qual");
                return not_supported_because(
                    n, "basic.lookup.qual",
                    "a member lookup in a class that is not yet defined");
            }
        } else if (x.kind != Entity::Kind::NamespaceEntity &&
                   x.kind != Entity::Kind::Enumeration) {
            return not_supported_because(n, "basic.lookup.qual",
                                         "a nested-name-specifier naming no "
                                         "class, namespace or enumeration");
        }
        /* [class.access]/4: access applies to the name used, so a
           typedef-name's (a template parameter's too), not that of the
           class it denotes */
        if (r.entity->entity().kind != Entity::Kind::NamespaceEntity) {
            /* [namespace.udecl]/19: a using-declaration of the member in the
               class named before :: gives it that class's access there */
            Optional<sema::Class> searched;
            if (!scope.entity.is_global() &&
                scope.entity.entity().kind == Entity::Kind::ClassType)
                searched = scope.entity.to_class();
            VTRY(allowed, member_access_allowed(t, r.entity.value(), searched));
        }
        VTRY(defined, define_member_enumeration(declared_of(e)));
        scope.entity = scope_at(e);
        scope.global = false;
        qualified = true;
    }
    if (!qualified && !scope.scalar)
        return not_supported_because(
            n, "basic.lookup.qual",
            "a nested-name-specifier with no named part");
    return scope;
}

/* c, a class template's specialization, has no definition to instantiate:
   neither its template nor a partial or explicit specialization matching
   it defines a class-specifier ([temp.class.spec.match]) */
bool SemanticAnalysis::undefined_specialization(sema::Class c) const
{
    const Entity &x = c.entity();
    if (x.kind != Entity::Kind::ClassType || !c.instantiated() || c.defined() ||
        c.complete())
        return false;
    const InstantiationRecord &record = instantiations[x.instantiation];
    if (record.defining || record.lazy || record.has_failure ||
        record.pattern || record.unmatched)
        return false;
    TemplateRef t = class_template_of(c);
    if (!t)
        return false;
    return !function_templates[t].definition;
}

} // namespace cplusplus

namespace cplusplus
{

Optional<sema::Scope> SemanticAnalysis::std_scope() const
{
    Optional<sema::Declared> found =
        global_scope().bound(tokens.files.identifiers.intern("std", 3) + 1);
    if (!found || !is_namespace(found) ||
        !scope_at(found.value()).std_namespace())
        return {};
    return scope_at(found.value());
}

} // namespace cplusplus
