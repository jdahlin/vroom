/*
 * declared-names.cpp: the names the grammar depends on.
 *
 * The grammar is not context-free: [dcl.type.simple] "type-name",
 * [temp.names] "template-name" and [namespace.def] "namespace-name" are
 * identifiers that were declared as such, so `T * x;` is a declaration or
 * an expression by what T is.  [basic.lookup]/1: "Name lookup associates the
 * use of a name with a set of declarations of that name."  The parser keeps
 * only what decides between productions: per declarative region
 * ([basic.scope.declarative]/1), which names it declares and as which kind.
 *
 * This is a stand-in for [basic.lookup], not an implementation of it: a
 * class's members and its bases' when they are classes it knows, no
 * hiding rules beyond the order of the scopes; of templates their kinds,
 * their parameters' scopes and which names depend on a parameter
 * (doc/PLAN-cxx-parse.md lists what each step adds).
 */
#include "../cplusplus-internal.h"

namespace cplusplus
{

declared_names::declared_names()
{
    /* [basic.scope.namespace]/3: "The outermost declarative region of a
       translation unit is also a namespace, called the global namespace." */
    scope &global = scopes.make();
    global.kind = scope_kind::namespace_;
    global.enclosing = global_namespace;
}

const declared_names::declaration *
declared_names::find(scope_index in, uint32_t name, unsigned depth,
                     optional<bool &> concrete) const
{
    if (depth == 0)
        missed_lookup++;
    uint32_t at = in.index();
    while (missed.size() <= at)
        missed.append({});
    /* (a region known to hold none of the names searched: no result) */
    const declaration *d = {};
    if (missed[at].lookup == missed_lookup && missed[at].depth <= depth)
        return d;
    d = find_uncached(in, name, depth, concrete);
    if (!d) {
        MissedRegion &m = missed[at];
        if (m.lookup != missed_lookup || depth < m.depth)
            m = {.lookup = missed_lookup, .depth = depth};
    }
    return d;
}

const declared_names::declaration *
declared_names::find_uncached(scope_index in, uint32_t name, unsigned depth,
                              optional<bool &> concrete) const
{
    const scope &s = scopes[in];
    /* the latest declaration first: a later one of another kind is the one
       in effect, except for a class (below) */
    const declaration *declarations = s.declarations.data();
    /* a large region is indexed by name as far as it is declared */
    bool indexed = s.declarations.size() > 16;
    size_t i = s.declarations.size();
    if (indexed) {
        by_name &names = s.names;
        for (size_t k = names.previous.size(); k < i; k++) {
            by_name::slot &at = names.of(declarations[k].name);
            names.previous.append(at.latest);
            at.latest = static_cast<uint32_t>(k + 1);
        }
        i = names.of(name).latest;
    }
    /* [basic.scope.hiding]/2: in one scope a function or object hides a
       class of its name whichever is declared first, so a type found is the
       result only when no earlier declaration is one of those */
    size_t hidden = 0; /* one past its index */
    while (i) {
        const declaration &d = declarations[i - 1];
        if (indexed)
            i = s.names.previous[i - 1];
        else
            i--;
        if (d.name != name)
            continue;
        if (ignoring_non_types && d.kind != name_kind::type_name &&
            d.kind != name_kind::template_name)
            continue;
        if (ignoring_non_scopes && d.kind != name_kind::type_name &&
            d.kind != name_kind::template_name &&
            d.kind != name_kind::namespace_name)
            continue;
        /* [namespace.udir]/6, [temp.names]/2: a function found here is
           one of an overload set with the functions of the namespaces
           nominated by a using-directive, and the set is a template-name
           when one of them is a function template (LLVM's unwrap<T>(ref)
           in namespace llvm, beside Core.cpp's global unwrap(ref)) */
        if (d.kind == name_kind::function && depth <= 16)
            for (const scope::searched &other : s.searched_with) {
                const declaration *t =
                    find(other.region, name, depth + 1, concrete);
                if (t && t->kind == name_kind::function_template)
                    return t;
            }
        if (d.kind == name_kind::type_name && !ignoring_non_types &&
            !ignoring_non_scopes) {
            if (!hidden)
                hidden = static_cast<size_t>(&d - declarations) + 1;
            continue;
        }
        if (hidden && d.kind != name_kind::function &&
            d.kind != name_kind::other &&
            d.kind != name_kind::function_template)
            return &declarations[hidden - 1];
        return &d;
    }
    if (hidden)
        return &declarations[hidden - 1];
    /* a using-directive can nominate a namespace that encloses this one:
       the depth stops a cycle */
    if (depth > 16)
        return nullptr;
    for (const scope::searched &other : s.searched_with) {
        const declaration *d = find(other.region, name, depth + 1, concrete);
        /* a base that is a nested class read in its enclosing class's
           first pass has its members only in its snapshot (class_body:
           names_only): a member of a class derived from it names them
           (llvm-strings' CharSet::MultiByteStateless : Base<UTF32> with
           CharT) */
        if (!d && scopes[other.region].kind == scope_kind::class_ &&
            scopes[other.region].complete)
            d = find(scopes[other.region].complete, name, depth + 1, concrete);
        if (d) {
            if (other.concrete && concrete)
                concrete.value() = true;
            return d;
        }
    }
    return nullptr;
}

/* the name's slot, made (latest 0) if there is none; no slot is removed, and
   an empty one has name
   UINT32_MAX */
declared_names::by_name::slot &declared_names::by_name::of(uint32_t name)
{
    if (2 * (used + 1) > slots.size()) {
        owned_array<slot> old;
        for (const slot &x : slots)
            old.append(x);
        size_t grown = 64;
        if (slots.size())
            grown = 2 * slots.size();
        slots.resize(grown);
        for (slot &x : slots)
            x = {.name = UINT32_MAX, .latest = 0};
        used = 0;
        for (const slot &x : old)
            if (x.name != UINT32_MAX)
                of(x.name).latest = x.latest;
    }
    size_t mask = slots.size() - 1;
    size_t i = (name * 0x9E3779B1u) & mask;
    while (slots[i].name != name && slots[i].name != UINT32_MAX)
        i = (i + 1) & mask;
    if (slots[i].name == UINT32_MAX) {
        slots[i].name = name;
        used++;
    }
    return slots[i];
}

scope_index declared_names::enter_namespace(uint32_t name, bool inline_)
{
    /* [namespace.def]/2: "If the identifier, when looked up, refers to a
       namespace-name ... that was introduced in the namespace in which the
       named-namespace-definition appears ..., the namespace-definition
       extends the previously-declared namespace." */
    if (name) {
        const scope &here = scopes[current_scope];
        for (size_t i = here.declarations.size(); i-- > 0;)
            if (here.declarations[i].name == name &&
                here.declarations[i].kind == name_kind::namespace_name) {
                current_scope = here.declarations[i].scope;
                return current_scope;
            }
    }
    scope_index enclosing = current_scope;
    if (!name && !inline_ && scopes[enclosing].unnamed.index()) {
        /* [namespace.unnamed]/1: "The unnamed-namespace-definition ... all
           occurrences of unique in a translation unit are replaced by the
           same identifier": the same namespace, searched with its
           enclosing one (the entry a rollback may have undone) */
        scope_index again = scopes[enclosing].unnamed;
        bool searched = false;
        for (const scope::searched &x : scopes[enclosing].searched_with)
            searched |= x.region == again;
        if (!searched) {
            scopes[enclosing].searched_with.append(
                {.region = again, .concrete = false});
            journal.append(enclosing.index() | 0x80000000u);
        }
        current_scope = again;
        return again;
    }
    scope &s = scopes.make();
    s.kind = scope_kind::namespace_;
    s.enclosing = enclosing;
    scope_index made = scope_index{static_cast<uint32_t>(scopes.size() - 1)};
    if (name) {
        scopes[enclosing].declarations.append(
            {.name = name, .kind = name_kind::namespace_name, .scope = made});
        journal.append(enclosing.index());
    }
    /* [namespace.unnamed]/1: an unnamed-namespace-definition behaves as if
       followed by `using namespace unique;`; [namespace.def]/7: "Members of
       an inline namespace can be used in most respects as though they were
       members of the enclosing namespace." */
    if (!name && !inline_)
        scopes[enclosing].unnamed = made;
    if (!name || inline_) {
        scopes[enclosing].searched_with.append(
            {.region = made, .concrete = false});
        journal.append(enclosing.index() | 0x80000000u);
    }
    current_scope = made;
    return made;
}

scope_index declared_names::enter(scope_kind kind)
{
    scope &s = scopes.make();
    s.kind = kind;
    s.enclosing = current_scope;
    current_scope = scope_index{static_cast<uint32_t>(scopes.size() - 1)};
    return current_scope;
}

void declared_names::reenter(scope_index region)
{
    current_scope = region;
}

void declared_names::leave()
{
    current_scope = scopes[current_scope].enclosing;
}

void declared_names::declare(uint32_t name, name_kind kind, scope_index region,
                             bool dependent)
{
    declare_in(declaring_scope(), name, kind, region, dependent);
}

void declared_names::declare_in(scope_index in, uint32_t name, name_kind kind,
                                scope_index region, bool dependent)
{
    /* [temp.names]/2: a name is a template-name when "name lookup finds
       ... an overload set that contains a function template": a function
       declared beside a function template of the same name does not hide
       it */
    if (kind == name_kind::function)
        for (const declaration &d : scopes[in].declarations)
            if (d.name == name && d.kind == name_kind::function_template)
                kind = name_kind::function_template;
    /* what is declared in a template-parameter scope is a template
       parameter: a non-type one's name is value-dependent
       ([temp.dep.constexpr]/2), so a simple-template-id it is an argument
       of is a dependent type ([temp.dep.type]) */
    if (scopes[in].kind == scope_kind::template_parameter)
        dependent = true;
    scopes[in].declarations.append(
        {.name = name, .kind = kind, .scope = region, .dependent = dependent});
    journal.append(in.index());
    if (scopes[in].kind == scope_kind::class_ && is_template_kind(kind)) {
        assume_member_template(name, kind == name_kind::variable_template);
        if (kind == name_kind::template_name)
            member_template_names[name] |= 4u;
        else
            member_template_names[name] |= 8u;
    }
}

void declared_names::assume_member_template(uint32_t name, bool variable)
{
    size_t old = member_template_names.size();
    if (name >= old) {
        member_template_names.resize(name + 1);
        for (size_t i = old; i <= name; i++)
            member_template_names[i] = 0;
    }
    member_template_names[name] |= 1u;
    if (variable)
        member_template_names[name] |= 2u;
}

bool declared_names::declared_as_member_template(uint32_t name) const
{
    return name < member_template_names.size() &&
           (member_template_names[name] & 1u) != 0;
}

bool declared_names::declared_as_member_variable_template(uint32_t name) const
{
    return name < member_template_names.size() &&
           (member_template_names[name] & 2u) != 0;
}

bool declared_names::declared_only_as_member_type_template(uint32_t name) const
{
    return name < member_template_names.size() &&
           (member_template_names[name] & (4u | 8u)) == 4u;
}

void declared_names::declare_template_parameter(uint32_t name, name_kind kind)
{
    /* [temp.param]/3: "A type-parameter whose identifier does not follow an
       ellipsis defines its identifier to be a typedef-name (if declared
       without template) or template-name (if declared with template) in
       the scope of the template declaration"; a type or template parameter
       is a dependent type ([temp.dep.type]/7) */
    bool dependent =
        kind == name_kind::type_name || kind == name_kind::template_name;
    scopes[current_scope].declarations.append(
        {.name = name, .kind = kind, .scope = 0, .dependent = dependent});
    journal.append(current_scope.index());
}

/* whether a template's parameters are in scope here ([temp.dep]: outside
   every template no name is dependent) */
bool declared_names::in_template() const
{
    if (!template_parameters_in_effect.empty())
        return true;
    for (scope_index s = current_scope;; s = scopes[s].enclosing) {
        if (scopes[s].kind == scope_kind::template_parameter)
            return true;
        if (s == global_namespace)
            return false;
    }
}

scope_index declared_names::declaring_scope() const
{
    scope_index s = current_scope;
    while (scopes[s].kind == scope_kind::template_parameter)
        s = scopes[s].enclosing;
    return s;
}

bool declared_names::within_template() const
{
    for (scope_index s = current_scope; s != global_namespace;
         s = scopes[s].enclosing) {
        if (scopes[s].kind == scope_kind::template_parameter)
            return true;
    }
    return false;
}

bool declared_names::within_class_template_member() const
{
    bool in_class = false;
    for (scope_index s = current_scope; s != global_namespace;
         s = scopes[s].enclosing) {
        if (scopes[s].kind == scope_kind::class_)
            in_class = true;
        else if (scopes[s].kind == scope_kind::template_parameter)
            return in_class;
    }
    return false;
}

bool declared_names::encloses_current(scope_index region) const
{
    for (scope_index s = current_scope;; s = scopes[s].enclosing) {
        if (s == region)
            return true;
        if (s == global_namespace)
            return false;
    }
}

scope_index declared_names::nearest_namespace_or_block() const
{
    scope_index s = current_scope;
    while (scopes[s].kind != scope_kind::namespace_ &&
           scopes[s].kind != scope_kind::block)
        s = scopes[s].enclosing;
    return s;
}

void declared_names::add_base(scope_index derived, scope_index base,
                              bool concrete)
{
    /* a class is not its own base ([class.derived]/2: "shall not be an
       incompletely defined class"): no cycle */
    if (derived == base)
        return;
    scopes[derived].searched_with.append(
        {.region = base, .concrete = concrete});
    journal.append(derived.index() | 0x80000000u);
}

scope_index declared_names::snapshot(scope_index region)
{
    /* not journaled: the copy is reachable only through set_complete, from
       the region whose member-specification is parsed again */
    scope &copy = scopes.make();
    const scope &s = scopes[region];
    copy.kind = s.kind;
    copy.enclosing = s.enclosing;
    for (const declaration &d : s.declarations)
        copy.declarations.append(d);
    scope_index result = scope_index{static_cast<uint32_t>(scopes.size() - 1)};
    /* a member enumeration's enumerators ([basic.scope.enum]): the first
       pass's rollback empties its region too, so the copy names a copy
       (C::SK::Builtin in a member function of C, clang's CGCallee) */
    for (size_t i = 0; i < scopes[result].declarations.size(); i++) {
        scope_index e = scopes[result].declarations[i].scope;
        if (e && scopes[e].kind == scope_kind::enumeration &&
            scopes[e].enclosing == region) {
            scope_index enumerators = snapshot(e);
            scopes[result].declarations[i].scope = enumerators;
        }
    }
    /* the recursion grows scopes: no reference is kept across it */
    for (size_t i = 0; i < scopes[region].searched_with.size(); i++) {
        scope::searched other = scopes[region].searched_with[i];
        /* the members of an anonymous union or struct of the region
           (add_base, decl-specifier.cpp): the first pass's rollback
           empties that region, so the copy has a copy of it too */
        if (scopes[other.region].kind == scope_kind::class_ &&
            scopes[other.region].enclosing == region)
            other.region = snapshot(other.region);
        scopes[result].searched_with.append(other);
    }
    return result;
}

void declared_names::define_class(scope_index in, uint32_t name,
                                  scope_index region)
{
    const scope &s = scopes[in];
    for (size_t i = s.declarations.size(); i-- > 0;) {
        const declaration &d = s.declarations[i];
        if (d.name != name)
            continue;
        if ((d.kind == name_kind::type_name ||
             d.kind == name_kind::template_name) &&
            d.scope && d.scope != region) {
            scopes[d.scope].searched_with.append(
                {.region = region, .concrete = false});
            journal.append(d.scope.index() | 0x80000000u);
        }
        return;
    }
}

void declared_names::set_complete(scope_index region, scope_index complete)
{
    scopes[region].complete = complete;
}

void declared_names::declare_namespace_alias(uint32_t name,
                                             scope_index nominated)
{
    scopes[current_scope].declarations.append(
        {.name = name, .kind = name_kind::namespace_name, .scope = nominated});
    journal.append(current_scope.index());
}

void declared_names::use_namespace(scope_index nominated)
{
    scopes[current_scope].searched_with.append(
        {.region = nominated, .concrete = false});
    journal.append(current_scope.index() | 0x80000000u);
}

void declared_names::rollback(mark m)
{
    while (journal.size() > m.journal) {
        uint32_t entry = journal.back();
        journal.resize(journal.size() - 1);
        scope &s = scopes[scope_index{entry & 0x7FFFFFFFu}];
        if (entry & 0x80000000u)
            s.searched_with.resize(s.searched_with.size() - 1);
        else {
            size_t last = s.declarations.size() - 1;
            if (s.names.previous.size() > last) {
                s.names.of(s.declarations[last].name).latest =
                    s.names.previous[last];
                s.names.previous.resize(last);
            }
            s.declarations.resize(last);
        }
    }
    current_scope = m.current;
}

name_kind declared_names::lookup_unqualified(uint32_t name,
                                             optional<scope_index &> scope,
                                             optional<bool &> dependent)
{
    /* [basic.lookup.unqual]/1: "In all the cases listed in
       [basic.lookup.unqual], the scopes are searched for a declaration in
       the order listed in each of the respective categories; name lookup
       ends as soon as a declaration is found for the name." */
    name_kind found = name_kind::not_declared;
    const declaration *d = nullptr;
    bool concrete = false;
    bool parameters_searched = false;
    for (scope_index s = current_scope;; s = scopes[s].enclosing) {
        /* [temp.local]/8: in the definition of a member of a class
           template outside the class, the template's parameters are found
           after the class's members and before the namespace's */
        if (!parameters_searched && scopes[s].kind == scope_kind::namespace_) {
            parameters_searched = true;
            for (size_t i = template_parameters_in_effect.size();
                 !d && i-- > 0;)
                d = find(template_parameters_in_effect[i], name, 0, concrete);
            if (d)
                break;
        }
        /* [class.mem]/6: in a complete-class context the class is
           complete: the region with every member is searched first, so
           that a member template declared after a function of the same
           name keeps the overload set a template-name ([temp.names]/2) */
        if (complete_contexts && scopes[s].complete)
            d = find(scopes[s].complete, name, 0, concrete);
        if (!d)
            d = find(s, name, 0, concrete);
        if (d || s == global_namespace)
            break;
    }
    if (d) {
        found = d->kind;
        bool is_dep = d->dependent && !concrete;
        if (scope)
            scope.value() = d->scope;
        if (dependent)
            dependent.value() = is_dep;
        if (is_dep)
            dependent_found++;
    }
    lookups.append({.name = name,
                    .from = current_scope,
                    .qualified = false,
                    .found = found});
    return found;
}

name_kind declared_names::lookup_elaborated(uint32_t name)
{
    ignoring_non_types = true;
    name_kind found = lookup_unqualified(name);
    ignoring_non_types = false;
    return found;
}

name_kind declared_names::lookup_unqualified_nested(
    uint32_t name, optional<scope_index &> scope, optional<bool &> dependent)
{
    ignoring_non_scopes = true;
    name_kind found = lookup_unqualified(name, scope, dependent);
    ignoring_non_scopes = false;
    return found;
}

name_kind declared_names::lookup_qualified_nested(scope_index in, uint32_t name,
                                                  optional<scope_index &> scope,
                                                  optional<bool &> dependent)
{
    ignoring_non_scopes = true;
    name_kind found = lookup_qualified(in, name, scope, dependent);
    ignoring_non_scopes = false;
    return found;
}

name_kind declared_names::lookup_qualified(scope_index in, uint32_t name,
                                           optional<scope_index &> scope,
                                           optional<bool &> dependent)
{
    /* [basic.lookup.qual]/1: "The name of a class or namespace member or
       enumerator can be referred to after the :: scope resolution operator
       applied to a nested-name-specifier that denotes its class, namespace,
       or enumeration." */
    name_kind found = name_kind::not_declared;
    const declaration *d = nullptr;
    bool concrete = false;
    if (complete_contexts && scopes[in].complete) {
        d = find(scopes[in].complete, name, 0, concrete);
        /* a declaration made in the region after the snapshot was taken
           (a member class defined outside the class's body,
           class Invoker::Impl { ... }, which declares Impl again) is the
           later one */
        const struct scope &region = scopes[in];
        size_t snapshot_size = scopes[region.complete].declarations.size();
        bool later = false;
        const declaration *current = find(in, name, 0, concrete);
        if (current && !region.declarations.empty() &&
            current >= region.declarations.data() &&
            current < region.declarations.data() + region.declarations.size())
            later = static_cast<size_t>(current - region.declarations.data()) >=
                    snapshot_size;
        if (later)
            d = current;
    }
    if (!d)
        d = find(in, name, 0, concrete);
    /* a nested class read in its enclosing class's first pass has its
       members rolled back (class_body: names_only) and kept only in its
       snapshot: once its '}' is passed they are the class's members */
    if (!d && scopes[in].complete && !encloses_current(in))
        d = find(scopes[in].complete, name, 0, concrete);
    if (d) {
        found = d->kind;
        /* [temp.dep]/1: outside a template nothing depends on a template
           parameter: a template's member named through a specialization
           (A<int>::alias::Item) is that specialization's */
        bool is_dep = d->dependent && !concrete && within_template();
        if (scope)
            scope.value() = d->scope;
        if (dependent)
            dependent.value() = is_dep;
        if (is_dep)
            dependent_found++;
    }
    lookups.append(
        {.name = name, .from = in, .qualified = true, .found = found});
    return found;
}

} // namespace cplusplus
