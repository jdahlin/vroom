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
module;

#include <stddef.h>
#include <stdint.h>

module cplusplus;

import :internal;

extern "C++" {

namespace cplusplus
{

DeclaredNames::DeclaredNames()
{
    start();
}

void DeclaredNames::start()
{
    /* [basic.scope.namespace]/3: "The outermost declarative region of a
       translation unit is also a namespace, called the global namespace." */
    Scope &global = scopes.make();
    global.kind = ScopeKind::Namespace;
    global.enclosing = global_namespace;
}

void DeclaredNames::release()
{
    scopes.release();
    name_indexes.release();
    lookups = {};
    journal = {};
    answers = {};
    last_asked = {};
    name_states = {};
    member_template_names = {};
    missed = {};
    template_parameters_in_effect = {};
    current_scope = global_namespace;
    read_module = {};
    dependent_found = 0;
    complete_contexts = 0;
    befriended = {};
    ignoring_non_types = false;
    ignoring_dependent_bases = false;
    ignoring_non_scopes = false;
    namespaces_only = false;
    epoch++;
    /* (it stays a table to use: the global namespace, with nothing in it) */
    start();
}

/* a region with more declarations than this is indexed by name */
static constexpr size_t searched_linearly = 16;

size_t DeclaredNames::latest_named(const Scope &s, uint32_t name) const
{
    size_t count = s.declarations.size();
    if (count <= searched_linearly)
        return named_before(s, name, count + 1);
    const ByName &names = names_of(s);
    auto at = names.latest.find(name);
    if (at == names.latest.end())
        return 0;
    return at->second;
}

size_t DeclaredNames::named_before(const Scope &s, uint32_t name,
                                   size_t i) const
{
    if (s.declarations.size() > searched_linearly)
        return name_indexes[s.by_name - 1].previous[i - 1];
    i--;
    while (i && s.declarations[i - 1].name != name)
        i--;
    return i;
}

Optional<const DeclaredNames::Declaration &>
DeclaredNames::find(ScopeIndex in, uint32_t name, unsigned depth,
                    Optional<bool &> concrete) const
{
    if (depth == 0)
        missed_lookup++;
    uint32_t at = in.index();
    while (missed.size() <= at)
        missed.append({});
    /* (a region known to hold none of the names searched: no result) */
    if (missed[at].lookup == missed_lookup && missed[at].depth <= depth &&
        missed[at].ignoring_bases == ignoring_dependent_bases)
        return none_value;
    Optional<const Declaration &> d = find_uncached(in, name, depth, concrete);
    if (!d) {
        MissedRegion &m = missed[at];
        if (m.lookup != missed_lookup || depth < m.depth ||
            m.ignoring_bases != ignoring_dependent_bases)
            m = {.lookup = missed_lookup,
                 .depth = depth,
                 .ignoring_bases = ignoring_dependent_bases};
    }
    return d;
}

Optional<const DeclaredNames::Declaration &>
DeclaredNames::find_uncached(ScopeIndex in, uint32_t name, unsigned depth,
                             Optional<bool &> concrete) const
{
    const Scope &s = scopes[in];
    /* the latest declaration first: a later one of another kind is the one
       in effect, except for a class (below) */
    const Declaration *declarations = s.declarations.data();
    /* [basic.scope.hiding]/2: in one scope a function or object hides a
       class of its name whichever is declared first, so a type found is the
       result only when no earlier declaration is one of those */
    size_t hidden = 0; /* one past its index */
    for (size_t i = latest_named(s, name); i; i = named_before(s, name, i)) {
        const Declaration &d = declarations[i - 1];
        if (d.seen_in && d.seen_in != read_module.module)
            continue;
        if (ignoring_non_types && d.kind != NameKind::TypeName &&
            d.kind != NameKind::TemplateName)
            continue;
        if (namespaces_only && d.kind != NameKind::NamespaceName)
            continue;
        if (ignoring_non_scopes && d.kind != NameKind::TypeName &&
            d.kind != NameKind::TemplateName &&
            d.kind != NameKind::NamespaceName)
            continue;
        /* [namespace.udir]/6, [temp.names]/2: a function found here is
           one of an overload set with the functions of the namespaces
           nominated by a using-directive, and the set is a template-name
           when one of them is a function template (LLVM's unwrap<T>(ref)
           in namespace llvm, beside Core.cpp's global unwrap(ref)) */
        if (d.kind == NameKind::Function && depth <= 16)
            for (const Scope::Searched &other : s.searched_with) {
                if (other.dependent && ignoring_dependent_bases)
                    continue;
                Optional<const Declaration &> t =
                    find(other.region, name, depth + 1, concrete);
                if (t && t->kind == NameKind::FunctionTemplate)
                    return t;
            }
        if (d.kind == NameKind::TypeName && !ignoring_non_types &&
            !ignoring_non_scopes) {
            if (!hidden)
                hidden = static_cast<size_t>(&d - declarations) + 1;
            continue;
        }
        if (hidden && d.kind != NameKind::Function &&
            d.kind != NameKind::Other && d.kind != NameKind::FunctionTemplate)
            return declarations[hidden - 1];
        return d;
    }
    if (hidden)
        return declarations[hidden - 1];
    /* a using-directive can nominate a namespace that encloses this one:
       the depth stops a cycle */
    if (depth > 16)
        return none_value;
    for (const Scope::Searched &other : s.searched_with) {
        /* (a block's using-directives: nominated_within, at their
           namespace) */
        if (s.kind == ScopeKind::Block &&
            scopes[other.region].kind == ScopeKind::Namespace)
            continue;
        if (other.dependent && ignoring_dependent_bases)
            continue;
        /* (the bases of a base that is not dependent, a specialization
           struct B : A<int>, are not either) */
        ScopedValue<bool> ignoring(
            ignoring_dependent_bases,
            ignoring_dependent_bases &&
                (scopes[other.region].kind != ScopeKind::Class ||
                 encloses_current(other.region)));
        Optional<const Declaration &> d =
            find(other.region, name, depth + 1, concrete);
        /* a base that is a nested class read in its enclosing class's
           first pass has its members only in its snapshot (class_body:
           names_only): a member of a class derived from it names them
           (llvm-strings' CharSet::MultiByteStateless : Base<UTF32> with
           CharT) */
        if (!d && scopes[other.region].kind == ScopeKind::Class &&
            scopes[other.region].complete)
            d = find(scopes[other.region].complete, name, depth + 1, concrete);
        if (!d)
            d = agreed_member(other.region, name, true, depth + 1);
        if (d) {
            if (other.concrete && concrete)
                concrete.value() = true;
            return d;
        }
    }
    return none_value;
}

/* [namespace.udir]/2: "During unqualified name lookup, the names appear as if
   they were declared in the nearest enclosing namespace which contains both
   the using-directive and the nominated namespace": what the directives of the
   blocks inside `in`, a namespace, make `name` there */
Optional<const DeclaredNames::Declaration &>
DeclaredNames::nominated_within(ScopeIndex in, uint32_t name) const
{
    Optional<const Declaration &> found;
    for (ScopeIndex s = current_scope; !(s == in); s = scopes[s].enclosing) {
        if (scopes[s].kind != ScopeKind::Block)
            continue;
        for (const Scope::Searched &other : scopes[s].searched_with) {
            if (scopes[other.region].kind != ScopeKind::Namespace)
                continue;
            ScopeIndex around = other.region;
            while (!(around == in) && !(around == global_namespace))
                around = scopes[around].enclosing;
            if (!(around == in))
                continue;
            bool concrete = false;
            Optional<const Declaration &> d =
                find(other.region, name, 1, concrete);
            if (d && (!found || d->kind == NameKind::FunctionTemplate))
                found = d;
        }
        if (s == global_namespace)
            break;
    }
    return found;
}

Optional<const DeclaredNames::Declaration &>
DeclaredNames::agreed_member(ScopeIndex of, uint32_t name, bool every,
                             unsigned depth) const
{
    const Scope &base = scopes[of];
    Optional<const Declaration &> agreed;
    if (base.kind != ScopeKind::Class || !base.declarations.empty())
        return none_value;
    for (ScopeIndex region : base.specializations) {
        const Scope &s = scopes[region];
        Optional<const Declaration &> d;
        if (!s.searched_with.empty() || latest_named(s, name))
            d = find(region, name, depth);
        if ((!d && every) || (d && agreed && d->kind != agreed->kind))
            return none_value;
        if (d)
            agreed = d;
    }
    return agreed;
}

Optional<const DeclaredNames::Declaration &>
DeclaredNames::find_in_specializations(ScopeIndex in, uint32_t name,
                                       unsigned depth) const
{
    if (depth > 16)
        return none_value;
    for (const Scope::Searched &other : scopes[in].searched_with) {
        if (scopes[other.region].kind != ScopeKind::Class ||
            (other.dependent && ignoring_dependent_bases))
            continue;
        Optional<const Declaration &> d =
            agreed_member(other.region, name, false, 1);
        if (!d)
            d = find_in_specializations(other.region, name, depth + 1);
        if (d)
            return d;
    }
    return none_value;
}

void DeclaredNames::ByName::index(const OwnedArray<Declaration> &declarations)
{
    for (size_t k = previous.size(); k < declarations.size(); k++) {
        uint32_t &last = latest[declarations[k].name];
        previous.append(last);
        last = static_cast<uint32_t>(k + 1);
    }
}

DeclaredNames::ByName &DeclaredNames::names_of(const Scope &s) const
{
    if (!s.by_name) {
        name_indexes.make();
        s.by_name = name_indexes.size();
    }
    ByName &names = name_indexes[s.by_name - 1];
    names.index(s.declarations);
    return names;
}

/* the namespace `name` that `in` or its inline namespace set
   ([namespace.def]/7) declares (0: none) */
ScopeIndex DeclaredNames::namespace_declared(ScopeIndex in, uint32_t name) const
{
    const Scope &here = scopes[in];
    for (size_t i = latest_named(here, name); i;
         i = named_before(here, name, i))
        if (here.declarations[i - 1].kind == NameKind::NamespaceName)
            return here.declarations[i - 1].scope;
    for (const Scope::Searched &other : here.searched_with)
        if (scopes[other.region].inline_namespace)
            if (ScopeIndex found = namespace_declared(other.region, name);
                found.index())
                return found;
    return 0;
}

ScopeIndex DeclaredNames::enter_namespace(uint32_t name, bool inline_)
{
    /* [namespace.def]/2: "If the identifier, when looked up, refers to a
       namespace-name ... that was introduced in the namespace in which the
       named-namespace-definition appears ..., the namespace-definition
       extends the previously-declared namespace." */
    if (name)
        if (ScopeIndex extended = namespace_declared(current_scope, name);
            extended.index()) {
            current_scope = extended;
            return extended;
        }
    ScopeIndex enclosing = current_scope;
    if (!name && !inline_ && scopes[enclosing].unnamed.index()) {
        /* [namespace.unnamed]/1: "The unnamed-namespace-definition ... all
           occurrences of unique in a translation unit are replaced by the
           same identifier": the same namespace, searched with its
           enclosing one (the entry a rollback may have undone) */
        ScopeIndex again = scopes[enclosing].unnamed;
        bool searched = false;
        for (const Scope::Searched &x : scopes[enclosing].searched_with)
            searched |= x.region == again;
        if (!searched) {
            search_with(enclosing, {.region = again, .concrete = false});
        }
        current_scope = again;
        return again;
    }
    Scope &s = scopes.make();
    s.kind = ScopeKind::Namespace;
    s.enclosing = enclosing;
    s.inline_namespace = inline_;
    ScopeIndex made = ScopeIndex{(scopes.size() - 1)};
    s.beyond_local = made;
    if (name) {
        add(enclosing,
            {.name = name, .kind = NameKind::NamespaceName, .scope = made});
    }
    /* [namespace.unnamed]/1: an unnamed-namespace-definition behaves as if
       followed by `using namespace unique;`; [namespace.def]/7: "Members of
       an inline namespace can be used in most respects as though they were
       members of the enclosing namespace." */
    if (!name && !inline_)
        scopes[enclosing].unnamed = made;
    if (!name || inline_) {
        search_with(enclosing, {.region = made, .concrete = false});
    }
    current_scope = made;
    return made;
}

ScopeIndex DeclaredNames::enter(ScopeKind kind)
{
    Scope &s = scopes.make();
    s.kind = kind;
    s.enclosing = current_scope;
    s.heads = template_parameters_in_effect.size();
    ScopeIndex made = ScopeIndex{(scopes.size() - 1)};
    s.beyond_local = is_local(kind) ? scopes[current_scope].beyond_local : made;
    current_scope = made;
    return current_scope;
}

void DeclaredNames::add(ScopeIndex to, const Declaration &d)
{
    Scope &s = scopes[to];
    /* (most regions declare a few names) */
    s.declarations.start_with_room(4);
    s.declarations.append(d);
    s.names_present |= name_bit(d.name);
    while (name_states.size() <= d.name)
        name_states.append({});
    NameState &state = name_states[d.name];
    state.changes++;
    state.local += is_local(s.kind);
    journal.append(to.index());
}

void DeclaredNames::search_with(ScopeIndex in, Scope::Searched other)
{
    Scope &s = scopes[in];
    s.searched_with.append(other);
    s.beyond_local = in;
    epoch++;
    journal.append(in.index() | 0x80000000u);
}

ScopeIndex DeclaredNames::first_with(uint32_t name) const
{
    if (!state_of(name).local)
        return scopes[current_scope].beyond_local;
    const uint64_t bit = name_bit(name);
    for (ScopeIndex s = current_scope;;) {
        const Scope &here = scopes[s];
        if (here.beyond_local == s ||
            ((here.names_present & bit) && latest_named(here, name)))
            return s;
        s = here.enclosing;
    }
}

void DeclaredNames::reenter(ScopeIndex region)
{
    current_scope = region;
}

void DeclaredNames::leave()
{
    current_scope = scopes[current_scope].enclosing;
}

void DeclaredNames::declare(uint32_t name, NameKind kind, ScopeIndex region,
                            bool dependent)
{
    declare_in(declaring_scope(), name, kind, region, dependent);
}

void DeclaredNames::declare_in(ScopeIndex in, uint32_t name, NameKind kind,
                               ScopeIndex region, bool dependent)
{
    /* [temp.names]/2: a name is a template-name when "name lookup finds
       ... an overload set that contains a function template": a function
       declared beside a function template of the same name does not hide
       it */
    if (kind == NameKind::Function) {
        const Scope &s = scopes[in];
        for (size_t i = latest_named(s, name); i; i = named_before(s, name, i))
            if (s.declarations[i - 1].kind == NameKind::FunctionTemplate) {
                kind = NameKind::FunctionTemplate;
                break;
            }
    }
    /* what is declared in a template-parameter scope is a template
       parameter: a non-type one's name is value-dependent
       ([temp.dep.constexpr]/2), so a simple-template-id it is an argument
       of is a dependent type ([temp.dep.type]) */
    if (scopes[in].kind == ScopeKind::TemplateParameter)
        dependent = true;
    uint32_t seen_in = 0;
    if (scopes[in].kind == ScopeKind::Namespace && !read_module.exporting &&
        kind != NameKind::NamespaceName)
        seen_in = read_module.module;
    add(in, {.name = name,
             .kind = kind,
             .scope = region,
             .dependent = dependent,
             .seen_in = seen_in});
    /* ([temp.local]/1: a class template's injected-class-name, whose region
       is the class's own, makes no other class's member of the name a
       template: rank<T>::value < 3 beside a class template `value`; a member
       alias template of the class's own specializations has that region too) */
    if (scopes[in].kind == ScopeKind::Class && is_template_kind(kind) &&
        (region != in || !injected_class_name(in, name))) {
        assume_member_template(name, kind == NameKind::VariableTemplate);
        if (kind == NameKind::TemplateName)
            member_template_names[name] |= 4u;
        else
            member_template_names[name] |= 8u;
    }
}

void DeclaredNames::assume_member_template(uint32_t name, bool variable)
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

bool DeclaredNames::declared_as_member_template(uint32_t name) const
{
    return name < member_template_names.size() &&
           (member_template_names[name] & 1u) != 0;
}

bool DeclaredNames::declared_as_member_variable_template(uint32_t name) const
{
    return name < member_template_names.size() &&
           (member_template_names[name] & 2u) != 0;
}

bool DeclaredNames::declared_only_as_member_type_template(uint32_t name) const
{
    return name < member_template_names.size() &&
           (member_template_names[name] & (4u | 8u)) == 4u;
}

void DeclaredNames::declare_template_parameter(uint32_t name, NameKind kind)
{
    /* [temp.param]/3: "A type-parameter whose identifier does not follow an
       ellipsis defines its identifier to be a typedef-name (if declared
       without template) or template-name (if declared with template) in
       the scope of the template declaration"; a type or template parameter
       is a dependent type ([temp.dep.type]/7) */
    bool dependent =
        kind == NameKind::TypeName || kind == NameKind::TemplateName;
    add(current_scope,
        {.name = name, .kind = kind, .scope = 0, .dependent = dependent});
}

/* whether a template's parameters are in scope here ([temp.dep]: outside
   every template no name is dependent) */
bool DeclaredNames::in_template() const
{
    if (!template_parameters_in_effect.empty())
        return true;
    for (ScopeIndex s = current_scope;; s = scopes[s].enclosing) {
        if (scopes[s].kind == ScopeKind::TemplateParameter)
            return true;
        if (s == global_namespace)
            return false;
    }
}

Optional<DeclaredNames::ParameterPosition>
DeclaredNames::template_parameter(ScopeIndex region, uint32_t name) const
{
    ParameterPosition found;
    bool declared = false;
    for (ScopeIndex s = region; scopes[s].kind == ScopeKind::TemplateParameter;
         s = scopes[s].enclosing) {
        found.head += declared;
        const OwnedArray<Declaration> &parameters = scopes[s].declarations;
        for (uint32_t i = 0; i < parameters.size() && !declared; i++) {
            declared = parameters[i].name == name;
            found.index = i;
        }
    }
    if (!declared)
        return {};
    return found;
}

ScopeIndex DeclaredNames::declaring_scope() const
{
    ScopeIndex s = current_scope;
    while (scopes[s].kind == ScopeKind::TemplateParameter)
        s = scopes[s].enclosing;
    return s;
}

bool DeclaredNames::within_template() const
{
    for (ScopeIndex s = current_scope; s != global_namespace;
         s = scopes[s].enclosing) {
        if (scopes[s].kind == ScopeKind::TemplateParameter)
            return true;
    }
    return false;
}

bool DeclaredNames::within_class_template_member() const
{
    bool in_class = false;
    for (ScopeIndex s = current_scope; s != global_namespace;
         s = scopes[s].enclosing) {
        if (scopes[s].kind == ScopeKind::Class)
            in_class = true;
        else if (scopes[s].kind == ScopeKind::TemplateParameter)
            return in_class;
    }
    return false;
}

bool DeclaredNames::encloses_current(ScopeIndex region) const
{
    for (ScopeIndex s = current_scope;; s = scopes[s].enclosing) {
        if (s == region)
            return true;
        if (s == global_namespace)
            return false;
    }
}

bool DeclaredNames::shares_template(ScopeIndex region) const
{
    for (ScopeIndex s = region; s != global_namespace; s = scopes[s].enclosing)
        if (scopes[s].kind == ScopeKind::TemplateParameter &&
            encloses_current(s))
            return true;
    return false;
}

ScopeIndex DeclaredNames::nearest_namespace_or_block() const
{
    ScopeIndex s = current_scope;
    while (scopes[s].kind != ScopeKind::Namespace &&
           scopes[s].kind != ScopeKind::Block)
        s = scopes[s].enclosing;
    return s;
}

void DeclaredNames::add_base(ScopeIndex derived, ScopeIndex base, bool concrete,
                             bool dependent)
{
    /* a class is not its own base ([class.derived]/2: "shall not be an
       incompletely defined class"): no cycle */
    if (derived == base)
        return;
    search_with(derived,
                {.region = base, .concrete = concrete, .dependent = dependent});
}

ScopeIndex DeclaredNames::snapshot(ScopeIndex region)
{
    /* not journaled: the copy is reachable only through set_complete, from
       the region whose member-specification is parsed again */
    Scope &copy = scopes.make();
    const Scope &s = scopes[region];
    copy.kind = s.kind;
    copy.enclosing = s.enclosing;
    copy.beyond_local = ScopeIndex{(scopes.size() - 1)};
    copy.declarations.start_with_room(s.declarations.size());
    for (const Declaration &d : s.declarations)
        copy.declarations.append(d);
    ScopeIndex result = ScopeIndex{(scopes.size() - 1)};
    /* a member enumeration's enumerators ([basic.scope.enum]): the first
       pass's rollback empties its region too, so the copy names a copy
       (C::SK::Builtin in a member function of C, clang's CGCallee) */
    for (size_t i = 0; i < scopes[result].declarations.size(); i++) {
        ScopeIndex e = scopes[result].declarations[i].scope;
        if (e && scopes[e].kind == ScopeKind::Enumeration &&
            scopes[e].enclosing == region) {
            ScopeIndex enumerators = snapshot(e);
            scopes[result].declarations[i].scope = enumerators;
        }
    }
    /* the recursion grows scopes: no reference is kept across it */
    for (size_t i = 0; i < scopes[region].searched_with.size(); i++) {
        Scope::Searched other = scopes[region].searched_with[i];
        /* the members of an anonymous union or struct of the region
           (add_base, decl-specifier.cpp): the first pass's rollback
           empties that region, so the copy has a copy of it too */
        if ((scopes[other.region].kind == ScopeKind::Class ||
             scopes[other.region].kind == ScopeKind::Enumeration) &&
            scopes[other.region].enclosing == region)
            other.region = snapshot(other.region);
        scopes[result].searched_with.append(other);
    }
    return result;
}

void DeclaredNames::define_type(ScopeIndex in, uint32_t name, ScopeIndex region)
{
    const Scope &s = scopes[in];
    size_t latest = latest_named(s, name);
    if (!latest)
        return;
    const Declaration &d = s.declarations[latest - 1];
    if ((d.kind == NameKind::TypeName || d.kind == NameKind::TemplateName) &&
        d.scope && d.scope != region) {
        search_with(d.scope, {.region = region, .concrete = false});
    }
}

void DeclaredNames::set_complete(ScopeIndex region, ScopeIndex complete)
{
    scopes[region].complete = complete;
    epoch++;
}

void DeclaredNames::declare_namespace_alias(uint32_t name, ScopeIndex nominated)
{
    add(current_scope,
        {.name = name, .kind = NameKind::NamespaceName, .scope = nominated});
}

void DeclaredNames::use_namespace(ScopeIndex nominated)
{
    search_with(current_scope, {.region = nominated, .concrete = false});
}

bool DeclaredNames::declared_since(ScopeIndex region, size_t count,
                                   uint32_t name) const
{
    const Scope &s = scopes[region];
    for (size_t i = count; i < s.declarations.size(); i++)
        if (s.declarations[i].name == name)
            return true;
    return false;
}

void DeclaredNames::rollback(Mark m)
{
    while (journal.size() > m.journal) {
        uint32_t entry = journal.back();
        journal.resize(journal.size() - 1);
        Scope &s = scopes[ScopeIndex{entry & 0x7FFFFFFFu}];
        if (entry & 0x80000000u) {
            s.searched_with.resize(s.searched_with.size() - 1);
            epoch++;
        } else {
            size_t last = s.declarations.size() - 1;
            NameState &state = name_states[s.declarations[last].name];
            state.changes++;
            state.local -= is_local(s.kind);
            if (s.by_name) {
                ByName &names = name_indexes[s.by_name - 1];
                if (names.previous.size() > last) {
                    names.latest[s.declarations[last].name] =
                        names.previous[last];
                    names.previous.resize(last);
                }
            }
            s.declarations.resize(last);
        }
    }
    current_scope = m.current;
}

/* [temp.local]/6: the parameter `name` of the template-heads in effect that
   are not the ones of the class `in` or around it: a member template's own,
   defined outside the class */
Optional<const DeclaredNames::Declaration &>
DeclaredNames::own_parameter(ScopeIndex in, uint32_t name) const
{
    bool concrete = false;
    for (size_t i = template_parameters_in_effect.size(); i > scopes[in].heads;
         i--)
        if (auto d =
                find(template_parameters_in_effect[i - 1], name, 0, concrete))
            return d;
    return none_value;
}

NameKind DeclaredNames::lookup_unqualified(uint32_t name,
                                           Optional<ScopeIndex &> scope,
                                           Optional<bool &> dependent)
{
    /* [basic.lookup.unqual]/1: "In all the cases listed in
       [basic.lookup.unqual], the scopes are searched for a declaration in
       the order listed in each of the respective categories; name lookup
       ends as soon as a declaration is found for the name." */
    while (answers.size() < answer_count)
        answers.append({});
    const uint32_t flags = complete_contexts << 3 |
                           static_cast<uint32_t>(namespaces_only) << 2 |
                           static_cast<uint32_t>(ignoring_non_types) << 1 |
                           static_cast<uint32_t>(ignoring_non_scopes);
    const uint32_t changes = state_of(name).changes;
    ScopeIndex granting = befriended.after;
    /* (a declaration of the name, or a region searched with another, since
       it was last asked may have changed where the search starts) */
    const auto holds = [&](const Answer &a) {
        return a.name == name && a.changes == changes && a.epoch == epoch &&
               a.flags == flags && a.granting == granting;
    };
    const bool again = last_asked.name == name &&
                       last_asked.from == current_scope &&
                       holds(answers[last_asked.answer]);
    ScopeIndex from = current_scope;
    if (!again) {
        if (!granting)
            from = first_with(name);
        last_asked = {
            .name = name,
            .from = current_scope,
            .answer = static_cast<uint32_t>(
                common::hash_u64(common::pair_key(name, from.index())) %
                answer_count)};
    }
    Answer &answer = answers[last_asked.answer];
    if (!again && (answer.from != from.index() || !holds(answer))) {
        Optional<const Declaration &> d;
        bool concrete = false;
        bool parameters_searched = false;
        bool within_directives = false;
        ScopedValue<bool> bases(ignoring_dependent_bases, true);
        for (ScopeIndex s = from;; s = scopes[s].enclosing) {
            /* [temp.local]/8: in the definition of a member of a class
               template outside the class, the template's parameters are found
               after the class's members and before the namespace's */
            if (!parameters_searched &&
                scopes[s].kind == ScopeKind::Namespace) {
                parameters_searched = true;
                for (size_t i = template_parameters_in_effect.size();
                     !d && i-- > 0;)
                    d = find(template_parameters_in_effect[i], name, 0,
                             concrete);
                if (d)
                    break;
            }
            /* (those of the member template's own head before the class) */
            if (scopes[s].kind == ScopeKind::Class) {
                d = own_parameter(s, name);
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
            if (scopes[s].kind == ScopeKind::Namespace && within_directives &&
                (!d || d->kind == NameKind::Function))
                if (auto other = nominated_within(s, name);
                    other && (!d || other->kind == NameKind::FunctionTemplate))
                    d = other;
            if (scopes[s].kind == ScopeKind::Block &&
                !scopes[s].searched_with.empty())
                within_directives = true;
            if (d || s == global_namespace)
                break;
            /* (once: the granting class may be a member of the other) */
            if (granting && s == befriended.member_of) {
                s = granting;
                granting = 0;
                d = find(s, name, 0, concrete);
                if (d)
                    break;
            }
        }
        for (ScopeIndex s = from; !d && s != global_namespace;
             s = scopes[s].enclosing)
            d = find_in_specializations(s, name);
        if (!d && dependent_bases_last) {
            ignoring_dependent_bases = false;
            for (ScopeIndex s = from; !d && s != global_namespace;
                 s = scopes[s].enclosing)
                d = find(s, name, 0, concrete);
        }
        answer = {.name = name,
                  .from = from.index(),
                  .changes = changes,
                  .epoch = epoch,
                  .flags = flags,
                  .granting = befriended.after};
        if (d) {
            answer.found = d->kind;
            answer.scope = d->scope;
            answer.declared = true;
            answer.dependent = d->dependent && !concrete;
        }
    }
    const NameKind found = answer.found;
    if (answer.declared) {
        if (scope)
            scope.value() = answer.scope;
        if (dependent)
            dependent.value() = answer.dependent;
        if (answer.dependent)
            dependent_found++;
    }
    if (record_lookups)
        lookups.append({.name = name,
                        .from = current_scope,
                        .qualified = false,
                        .found = found});
    return found;
}

bool DeclaredNames::finds_template_parameter(uint32_t name)
{
    bool concrete = false;
    bool parameters_searched = false;
    for (ScopeIndex s = current_scope;; s = scopes[s].enclosing) {
        if (!parameters_searched && scopes[s].kind == ScopeKind::Namespace) {
            parameters_searched = true;
            for (size_t i = template_parameters_in_effect.size(); i-- > 0;)
                if (find(template_parameters_in_effect[i], name, 0, concrete))
                    return true;
        }
        if (scopes[s].kind == ScopeKind::Class && own_parameter(s, name))
            return true;
        if (find(s, name, 0, concrete))
            return scopes[s].kind == ScopeKind::TemplateParameter;
        if (s == global_namespace)
            return false;
    }
}

NameKind DeclaredNames::lookup_elaborated(uint32_t name)
{
    ignoring_non_types = true;
    NameKind found = lookup_unqualified(name);
    ignoring_non_types = false;
    return found;
}

NameKind DeclaredNames::lookup_unqualified_nested(uint32_t name,
                                                  Optional<ScopeIndex &> scope,
                                                  Optional<bool &> dependent)
{
    ignoring_non_scopes = true;
    NameKind found = lookup_unqualified(name, scope, dependent);
    ignoring_non_scopes = false;
    return found;
}

NameKind DeclaredNames::lookup_qualified_nested(ScopeIndex in, uint32_t name,
                                                Optional<ScopeIndex &> scope,
                                                Optional<bool &> dependent)
{
    ignoring_non_scopes = true;
    NameKind found = lookup_qualified(in, name, scope, dependent);
    ignoring_non_scopes = false;
    return found;
}

NameKind DeclaredNames::lookup_qualified(ScopeIndex in, uint32_t name,
                                         Optional<ScopeIndex &> scope,
                                         Optional<bool &> dependent)
{
    /* [basic.lookup.qual]/1: "The name of a class or namespace member or
       enumerator can be referred to after the :: scope resolution operator
       applied to a nested-name-specifier that denotes its class, namespace,
       or enumeration." */
    NameKind found = NameKind::NotDeclared;
    Optional<const Declaration &> d;
    bool concrete = false;
    bool qualifier_depends = true;
    if (dependent) {
        qualifier_depends = dependent.value();
        dependent.value() = false;
    }
    if (complete_contexts && scopes[in].complete) {
        d = find(scopes[in].complete, name, 0, concrete);
        /* a declaration made in the region after the snapshot was taken
           (a member class defined outside the class's body,
           class Invoker::Impl { ... }, which declares Impl again) is the
           later one */
        const struct Scope &region = scopes[in];
        size_t snapshot_size = scopes[region.complete].declarations.size();
        bool later = false;
        Optional<const Declaration &> current = find(in, name, 0, concrete);
        if (current && !region.declarations.empty()) {
            const Declaration *at = &current.value();
            if (at >= region.declarations.data() &&
                at < region.declarations.data() + region.declarations.size())
                later = static_cast<size_t>(at - region.declarations.data()) >=
                        snapshot_size;
        }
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
    if (!d)
        d = find_in_specializations(in, name);
    if (d) {
        found = d->kind;
        /* [temp.dep]/1: outside a template nothing depends on a template
           parameter: a template's member named through a specialization
           (A<int>::alias::Item) is that specialization's */
        bool is_dep = d->dependent && !concrete && within_template();
        /* (nor in another template, of a class that is none of the current
           instantiation's: Base<int>::string_type is what Base's says it is
           for int, unless the qualifier depends) */
        if (is_dep && !qualifier_depends && scopes[in].kind == ScopeKind::Class)
            is_dep = shares_template(in);
        if (scope)
            scope.value() = d->scope;
        if (dependent)
            dependent.value() = is_dep;
        if (is_dep)
            dependent_found++;
    }
    if (record_lookups)
        lookups.append(
            {.name = name, .from = in, .qualified = true, .found = found});
    return found;
}

} // namespace cplusplus

} // extern "C++"
