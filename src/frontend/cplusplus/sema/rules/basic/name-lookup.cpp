/*
 * name-lookup.cpp: [basic.lookup.unqual], [namespace.def]/7 and
 * [namespace.udir], see name-lookup.h.
 */
module;

#include <stdint.h>
#include "common/fail.h"

module cplusplus;

import :internal;
import :context;
import :rules_basic;
import :model;
import :rules_class;

extern "C++" {

namespace cplusplus::sema
{

/* the innermost namespace scope `region` is in, itself if it is one */
static Scope namespace_around(Scope region)
{
    while (region.kind() != ScopeKind::Namespace)
        region = *region.enclosing();
    return region;
}

/* [namespace.udir]/2: "the nearest enclosing namespace which contains
   both the using-directive and the nominated namespace" */
static Scope common_namespace(Scope directive, Scope nominated)
{
    for (Optional<Scope> a = namespace_around(directive); a; a = a->enclosing())
        for (Optional<Scope> b = nominated; b; b = b->enclosing())
            if (*a == *b)
                return *a;
    VBUG("two namespaces in no namespace");
}

bool NameLookup::considers(Declaration target) const
{
    if (which == LookupFor::Any)
        return true;
    if (which == LookupFor::Namespace)
        return static_cast<bool>(target.as_namespace());
    if (target.as_class() || target.as_enumeration() || target.as_type_alias())
        return true;
    if (auto parameter = target.as_template_parameter())
        return *parameter != TemplateParameterKind::NonType;
    if (auto t = target.as_template())
        return t->templated() == DeclarationKind::Class ||
               t->templated() == DeclarationKind::TypeAlias;
    return which == LookupFor::Qualifier && target.as_namespace();
}

Optional<DeclarationIndex> NameLookup::limit_in(Scope region) const
{
    if (region.kind() == ScopeKind::Namespace)
        return context.namespace_limit(horizon);
    if (region.is_block())
        return horizon;
    return none_value;
}

LookupResult NameLookup::declared_in(Scope region, Name name) const
{
    if (!limited())
        return context.lookup_in(region, name);
    LookupResult here = context.lookup_in(region, name);
    auto limit = limit_in(region);
    if (!limit)
        return here;
    if (!name.is_allocation() || !region.is_global()) {
        LookupResult earlier = here.declared_before(*limit);
        if (!earlier.empty())
            return earlier;
        /* [basic.scope.hiding]/2: the class or enumeration, which what hides
           it now did not yet */
        ScratchFrame<Declaration> type(context.scratch);
        if (auto hidden = region.hidden_type(name);
            hidden && hidden->index().precedes(*limit))
            type.append(*hidden);
        if (type.empty())
            return {};
        return context.found_together(type.span());
    }
    /* [basic.stc.dynamic]/2: those every translation unit declares
       implicitly are declared from its start, though sema makes them where
       the first is used */
    ScratchFrame<Declaration> found(context.scratch);
    for (auto entry = here.begin(); entry != here.end(); ++entry) {
        Declaration introduction = entry.entry().introduction();
        auto function = introduction.as_function();
        if (introduction.index().precedes(*limit) ||
            (function && function->is_implicitly_declared_allocation()))
            found.append(introduction);
    }
    if (found.empty())
        return {};
    return context.found_together(found.span());
}

bool NameLookup::follows(Scope region, UsingDirectiveIndex directive) const
{
    if (!context.sees_directive(directive))
        return false;
    if (!limited())
        return true;
    auto limit = limit_in(region);
    if (!limit)
        return true;
    DeclarationIndex next = context.declared_after(directive);
    /* (a namespace's before the template has the template after it; a
       block's may have nothing declared between it and the name) */
    return next.precedes(*limit) || (region.is_block() && next == *limit);
}

Optional<Declaration> NameLookup::considered(Scope region, Name name) const
{
    /* (what it is not for changes nothing: glibc's `timezone`, a variable, for
       `struct timezone`) */
    context.aside(true);
    LookupResult here = declared_in(region, name);
    context.aside(false);
    for (auto entry = here.begin(); entry != here.end(); ++entry)
        if (considers(*entry)) {
            context.uses(here);
            return entry.entry().introduction();
        }
    /* [basic.scope.hiding]/2: a class or enumeration another name of the
       scope hides */
    if (which != LookupFor::Type && which != LookupFor::Qualifier)
        return none_value;
    auto hidden = region.hidden_type(name);
    if (auto limit = limit_in(region);
        hidden && limit && !hidden->index().precedes(*limit))
        return none_value;
    return hidden;
}

void NameLookup::nominations(Scope directive, Scope region,
                             Nominations &nominated, Optional<uint32_t> through)
{
    for (auto cursor = region.first_directive(); cursor;) {
        UsingDirectiveIndex written = *cursor;
        Scope named = context.next_directive(cursor).members();
        if (!follows(region, written) || named == directive ||
            !nominated.known.insert(named.index()))
            continue;
        context.searches_directives(named, nominated.name);
        nominated.list.append({.region = named,
                               .appears_in = common_namespace(directive, named),
                               .token = context.written_at(written),
                               .through = through});
        /* /4: "The using-directive is transitive: if a scope contains a
           using-directive that nominates a second namespace that itself
           contains using-directives, the effect is as if the
           using-directives from the second namespace also appeared in the
           first." */
        nominations(directive, named, nominated, nominated.list.size() - 1);
    }
    /* [namespace.def]/7: its inline namespaces' directives as its own */
    for (auto inner = region.first_inline_namespace(); inner;
         inner = inner->next_inline()) {
        context.searches_directives(inner->members(), nominated.name);
        nominations(directive, inner->members(), nominated, through);
    }
}

void NameLookup::found_through(const Nominations &nominated, uint32_t i) const
{
    if (!context.watch())
        return;
    for (Optional<uint32_t> at = i; at; at = nominated.list[*at].through)
        (*context.watch()).uses_text(nominated.list[*at].token);
}

void NameLookup::of_operands(CheckedSpan<const Expression> given)
{
    if (!context.watch())
        return;
    uint32_t i = 0;
    for (Expression operand : given)
        operands[i++] = operand.type().stored();
}

/* [basic.lookup.unqual]/1: the scopes from the current one outward, the
   first that has a declaration of the name ([basic.lookup]/1: lookup stops
   there), each with its inline namespace set; /2: "The declarations from
   the namespace nominated by a using-directive become visible in a
   namespace enclosing the using-directive" */
Analysed<LookupResult> NameLookup::resolved(Context &context,
                                            Analysed<LookupResult> found,
                                            Name name, Location at)
{
    if (!found)
        return found;
    auto first = found->first();
    if (first && first->kind() == DeclarationKind::UnresolvedUsing) {
        Failed failed = context.ill_formed(at, "namespace.udecl",
                                           "reference to unresolved using "
                                           "declaration '{}'",
                                           name);
        context.note(first->where(), "using declaration annotated with "
                                     "'using_if_exists' here");
        return failed;
    }
    if (first) {
        auto position = first->template_parameter_position();
        if ((position && position->pack) || names_pack(*first))
            context.pack_named = true;
        auto second = found->begin();
        const bool independent = is_name_independent(*first);
        if (independent)
            ++second;
        if (independent && second != found->end() &&
            is_name_independent(*second) && name == context.name_of("_")) {
            Failed failed = context.ill_formed(
                at, "basic.lookup",
                "ambiguous reference to placeholder '_', which is defined "
                "multiple times");
            for (Declaration d : *found)
                context.note(d.where(), "placeholder declared here");
            return failed;
        }
    }
    return found;
}

/* whether the grammar goes by what `d` is ([temp.names], [dcl.type.simple],
   [namespace.def]).  `is_named_before_less`: a < is behind the name */
static bool is_grammatical(Declaration d, bool is_named_before_less)
{
    if (auto t = d.as_template())
        return is_named_before_less ||
               t->templated() != DeclarationKind::Function;
    return d.as_namespace() || d.as_class() || d.as_enumeration() ||
           d.as_type_alias();
}

void NameLookup::tell_parsed(SyntaxElement written)
{
    if (!context.watch() || written.is_token())
        return;
    /* (not watched, what a lookup does not find is not told: a local
       variable's name is among them) */
    const SyntaxRef body(written);
    const uint32_t end = body.end_token().index();
    Optional<Scope> region; /* of the name before the :: */
    bool is_qualified = false;
    bool is_behind_name = false; /* or behind a name's template arguments */
    for (uint32_t t = body.first_token().index(); t < end; t++) {
        const auto e = SyntaxElement::from_token(TokenIndex(t));
        if (!e.is_identifier()) {
            const bool was_qualifier = e.is(PreprocessingOpOrPunc::ColonColon);
            /* (::name) */
            if (was_qualifier && !is_behind_name)
                region = context.global_scope();
            is_behind_name = e.is(PreprocessingOpOrPunc::Greater) ||
                             e.is(PreprocessingOpOrPunc::GreaterGreater) ||
                             e.is(PreprocessingOpOrPunc::RightParenthesis);
            is_qualified = was_qualifier;
            if (!was_qualifier)
                region = none_value;
            /* (a member's name, behind a . or ->, is looked up in its class) */
            if (e.is(PreprocessingOpOrPunc::Dot) ||
                e.is(PreprocessingOpOrPunc::Arrow))
                t++;
            continue;
        }
        is_behind_name = true;
        const auto next = SyntaxElement::from_token(TokenIndex(t + 1));
        const bool is_less = next.is(PreprocessingOpOrPunc::Less);
        const bool is_qualifier = next.is(PreprocessingOpOrPunc::ColonColon);
        const Optional<Scope> in = region;
        region = none_value;
        if (is_qualified && !in) {
            /* (in a class, or in what a template's argument decides) */
            is_qualified = false;
            continue;
        }
        const Name name = context.name(e);
        const Location at = context.location(e);
        Optional<Declaration> found;
        {
            const Diagnostics::Trap trap(context);
            const Optional<PrefixWatch &> watch = context.watch();
            context.watched_by(none_value);
            auto all = is_qualified ? in_namespace(*in, name, at)
                                    : unqualified(name, at);
            context.watched_by(watch);
            if (all)
                found = all->first();
        }
        const bool is_sure =
            is_qualified || is_less || is_qualifier || next.is_identifier();
        is_qualified = false;
        if (!found || !is_grammatical(*found, is_less))
            continue;
        /* (a name alone may be a variable's that the body declares: for the
           unit's own text that is taken to be the type) */
        if (is_sure || context.early_end)
            context.uses(*found);
        if (auto n = found->as_namespace(); n && is_qualifier)
            region = n->members();
    }
}

/* P2169R4 (C++26, clang's extension before it): a variable with automatic
   storage duration, structured binding, init-capture or non-static data
   member of the name _ may be declared again; no use may then name it */
bool NameLookup::is_name_independent(Declaration d)
{
    return d.as_variable() || d.as_data_member();
}

bool NameLookup::placeholder_again(Context &context, Name name, Location at,
                                   Optional<Declaration> earlier)
{
    if (!(name == context.name_of("_")) ||
        (earlier && !is_name_independent(*earlier)))
        return false;
    if (!context.has(LanguageFeature::PlaceholderVariables))
        context.extension_warning(
            at, "c++26-extensions",
            "placeholder variables are a C++2c extension");
    return true;
}

/* (what a using-declaration in a block brought was looked for there without
   what it is for, DeclarationRules::using_declarator: the use says it) */
void NameLookup::tell_brought(const LookupResult &found, Name name) const
{
    if (!context.watch() || found.empty() ||
        !found.begin().entry().scope().is_block())
        return;
    /* (none of theirs is hidden by the block's) */
    Restore<Context::Searching> searched(context.searching,
                                         context.searching_beyond());
    for (auto it = found.begin(); it != found.end(); ++it)
        if (it.entry().is_using())
            for (Optional<Scope> region = (*it).scope(); region;
                 region = region->enclosing()) {
                context.searches(*region, name);
                auto named = region->owner();
                auto space = named ? named->as_namespace() : none_value;
                if (!space || !space->is_inline())
                    break;
            }
}

Analysed<LookupResult> NameLookup::unqualified(Name name, Location at)
{
    Optional<Scope> start = context.scope();
    /* OPTIMIZATION: most names are found in a block, a function's parameters
       or a namespace that no using-directive or inline namespace adds to,
       with only such scopes before it */
    if (which == LookupFor::Any && !limited() && !outermost &&
        !context.friend_declarator && !context.has_refused_names() &&
        !context.watch())
        while (start) {
            Scope region = start->past_blocks_without(name);
            start = region;
            if ((!region.is_block() && region.kind() != ScopeKind::Namespace) ||
                region.first_directive() || region.has_inline_namespaces())
                break;
            LookupResult found = LookupResult::in(region, name);
            if (!found.empty()) {
                /* (of a function, or of a variable alone of its name outside
                   templates, resolved asks nothing) */
                DeclarationKind kind = found.first()->kind();
                if (kind == DeclarationKind::Function ||
                    (kind == DeclarationKind::Variable &&
                     ++found.begin() == found.end() && !context.may_depend()))
                    return found;
                return resolved(context, found, name, at);
            }
            start = region.enclosing();
        }
    Nominations nominated(context.scratch, name);
    bool renamed = false;
    for (Optional<Scope> region = start; region; region = region->enclosing()) {
        /* (each of these asks something of a block that lacks the name) */
        if (!context.friend_declarator && !outermost &&
            !context.has_refused_names())
            region = region->past_blocks_without(name);
        if (region->is_template_parameters()) {
            if (renamed)
                continue;
            renamed = region->renames_parameters();
        }
        /* /10: "a name used in the function declarator and not part
           of a template-argument in the declarator-id is first looked up in the
           scope of the member function's class" (clang: of a namespace's
           function, in the namespace) */
        if (context.friend_declarator &&
            context.friend_declarator->granting == *region) {
            auto first = in_scope(context.friend_declarator->region, name, at);
            if (!first || !first->empty())
                return first;
        }
        if (members_ignored && region->kind() == ScopeKind::Class)
            continue;
        context.searches_directives(*region, name);
        if (region->first_directive() || region->has_inline_namespaces())
            nominations(namespace_around(*region), *region, nominated);
        if (region->kind() != ScopeKind::Namespace || nominated.list.empty()) {
            auto found = in_scope(*region, name, at);
            if (!found)
                return found.failure();
            /* [expr.prim.lambda.closure]/12: "for purposes of name lookup ...
               the compound-statement is considered in the context of the
               lambda-expression": of the closure type's members, the
               init-captures alone are found */
            if (!found->empty() && !found->first()->as_data_member() &&
                region->owner() && region->owner()->as_class() &&
                region->owner()->as_class()->closure())
                continue;
            if (!found->empty()) {
                context.uses_as_hiding(*found,
                                       {.region = region->index(),
                                        .name = name,
                                        .unqualified = true,
                                        .operands = operands},
                                       at);
                tell_brought(*found, name);
                return resolved(context, found, name, at);
            }
            if (outermost && *outermost == *region)
                return found;
            /* ([basic.scope.hiding]/1: one that is ill-formed hides what is
               around its block all the same) */
            if (region->is_block())
                if (auto origin = context.refused(*region, name))
                    return context.refused_quietly(*origin);
            continue;
        }
        Found found(context.scratch);
        collect(*region, name, found);
        for (uint32_t i = 0; i < nominated.list.size(); i++) {
            uint32_t before = found.list.size();
            if (nominated.list[i].appears_in == *region)
                collect(nominated.list[i].region, name, found);
            if (found.list.size() != before)
                found_through(nominated, i);
        }
        if (!found.list.empty() || (outermost && *outermost == *region)) {
            auto all = together(found.list, name, at);
            if (all)
                context.uses_as_hiding(*all,
                                       {.region = region->index(),
                                        .name = name,
                                        .unqualified = true,
                                        .operands = operands},
                                       at);
            return resolved(context, all, name, at);
        }
    }
    /* [impl.sema]: a name whose declaration was refused */
    Optional<uint32_t> held;
    for (Optional<Scope> region = context.scope(); region && !held;
         region = region->enclosing())
        held = refused(*region, name);
    for (Nominated n : nominated.list)
        if (!held)
            held = refused(n.region, name);
    if (held)
        return context.refused_quietly(*held);
    return LookupResult();
}

void NameLookup::declaring(Scope region, Name name, ScratchFrame<Scope> &out)
{
    LookupResult here = context.lookup_in(region, name);
    for (auto it = here.begin(); it != here.end(); ++it)
        if (!it.entry().is_using()) {
            out.append(region);
            break;
        }
    for (auto inner = region.first_inline_namespace(); inner;
         inner = inner->next_inline())
        declaring(inner->members(), name, out);
}

Optional<uint32_t> NameLookup::refused(Scope region, Name name) const
{
    if (auto origin = context.refused(region, name))
        return origin;
    for (auto inner = region.first_inline_namespace(); inner;
         inner = inner->next_inline())
        if (auto origin = refused(inner->members(), name))
            return origin;
    return none_value;
}

/* [namespace.def]/7: "Members of an inline namespace can be used in most
   respects as though they were members of the enclosing namespace."; "The
   inline namespace set of N is the transitive closure of all inline
   namespaces in N."  (a scope without an inline namespace, nearly every
   one, is searched alone) */
Analysed<LookupResult> NameLookup::in_scope(Scope region, Name name,
                                            Location at)
{
    /* [class.member.lookup]: a class's scope, its bases' too */
    Optional<Class> naming;
    if (auto owner = region.owner())
        if (auto class_ = owner->as_class()) {
            auto members =
                MemberLookupRules(context, *this).lookup(*class_, name, at);
            if (!members)
                return members.failure();
            if (which == LookupFor::Any || members->found.empty() ||
                members->found.is_injected())
                return members->found;
            region = *members->found.scope();
            naming = class_;
        }
    if (which == LookupFor::Any && !region.has_inline_namespaces())
        return declared_in(region, name);
    Found found(context.scratch);
    collect(region, name, found);
    auto types = together(found.list, name, at);
    if (!types || !naming || types->empty())
        return types;
    LookupResult members = *types;
    members.named_in(*naming);
    return members;
}

/* a namespace a qualified lookup searches, and whether it declares the
   name, past which its using-directives are not followed */
struct Searched {
    Scope region;
    bool declares;
    /* the using-directive it is searched for, if one, and that of the list
       whose namespace has it */
    Optional<uint32_t> token;
    Optional<uint32_t> through;
};

/* [namespace.qual]/2: "Let S'(X, m) be the set of all declarations of m in
   X and the inline namespace set of X ([namespace.def]) ... If S'(X, m) is
   not empty, S(X, m) is S'(X, m); otherwise, S(X, m) is the union of
   S(Ni, m) for all namespaces Ni nominated by using-directives in X and its
   inline namespace set." */
/* S'(region, name) is not empty: no using-directive of theirs is followed */
bool NameLookup::declared_inline(Scope region, Name name) const
{
    if (considered(region, name))
        return true;
    for (auto inner = region.first_inline_namespace(); inner;
         inner = inner->next_inline())
        if (declared_inline(inner->members(), name))
            return true;
    return false;
}

Analysed<LookupResult> NameLookup::in_namespace(Scope region, Name name,
                                                Location at)
{
    auto own = in_scope(region, name, at);
    if (own)
        context.uses_as_hiding(
            *own,
            {.region = region.index(), .name = name, .unqualified = false}, at);
    if (!own || !own->empty())
        return own;
    ScratchFrame<Searched> searched(context.scratch);
    searched.append({.region = region,
                     .declares = false,
                     .token = none_value,
                     .through = none_value});
    IndexSet<ScopeIndex> known;
    known.insert(region.index());
    for (uint32_t i = 0; i < searched.size(); i++) {
        Scope in = searched[i].region;
        if (declared_inline(in, name)) {
            Searched here = searched[i];
            here.declares = true;
            searched.set(i, here);
            for (Optional<uint32_t> by = i; by && context.watch();
                 by = searched[*by].through)
                if (searched[*by].token)
                    (*context.watch()).uses_text(*searched[*by].token);
            continue;
        }
        context.searches_directives(in, name);
        for (auto inner = in.first_inline_namespace(); inner;
             inner = inner->next_inline())
            if (known.insert(inner->members().index()))
                searched.append({.region = inner->members(),
                                 .declares = false,
                                 .token = none_value,
                                 .through = i});
        for (auto cursor = in.first_directive(); cursor;) {
            UsingDirectiveIndex written = *cursor;
            Scope named = context.next_directive(cursor).members();
            if (follows(in, written) && known.insert(named.index()))
                searched.append({.region = named,
                                 .declares = false,
                                 .token = context.written_at(written),
                                 .through = i});
        }
    }
    Found found(context.scratch);
    Optional<uint32_t> held;
    for (Searched s : searched) {
        if (!held)
            held = context.refused(s.region, name);
        if (s.declares)
            collect(s.region, name, found);
    }
    if (found.list.empty() && held)
        return context.refused_quietly(*held);
    return together(found.list, name, at);
}

/* the type a class's, enumeration's or typedef-name's declaration names */
static Optional<Type> named_type(Declaration d)
{
    if (auto aliased = d.as_type_alias())
        return aliased;
    if (d.as_class())
        return Type::of_class(d);
    if (auto e = d.as_enumeration();
        e && e->underlying_type() != FundamentalType::None)
        return Type::of_enumeration(*e);
    return none_value;
}

/* [dcl.link]/6: "Two declarations for a function with C language linkage
   with the same function name ... that appear in different namespace scopes
   refer to the same function"; two typedef-names of one type name it */
bool NameLookup::same_entity(Declaration a, Declaration b)
{
    if (a == b)
        return true;
    if (a.has_c_language_linkage() && b.has_c_language_linkage()) {
        auto f = a.as_function();
        auto g = b.as_function();
        if (f && g)
            return f->parameters() == g->parameters();
        return a.as_variable() && b.as_variable();
    }
    auto one = named_type(a);
    auto other = named_type(b);
    return one && other && *one == *other;
}

static bool function_or_template(Declaration target)
{
    if (auto t = target.as_template())
        return t->templated() == DeclarationKind::Function;
    return static_cast<bool>(target.as_function());
}

void NameLookup::add(Declaration introduction, Found &found)
{
    Declaration target = LookupEntry(introduction).target();
    if (!found.targets.insert(target.index()))
        return;
    /* (an overload is one entity with itself alone) */
    if (!function_or_template(target) || target.has_c_language_linkage())
        for (Declaration earlier : found.list)
            if (same_entity(LookupEntry(earlier).target(), target))
                return;
    found.list.append(introduction);
}

void NameLookup::collect(Scope region, Name name, Found &found)
{
    if (which == LookupFor::Any) {
        LookupResult here = declared_in(region, name);
        for (auto entry = here.begin(); entry != here.end(); ++entry)
            add(entry.entry().introduction(), found);
    } else if (auto one = considered(region, name)) {
        add(*one, found);
    }
    for (auto inner = region.first_inline_namespace(); inner;
         inner = inner->next_inline())
        collect(inner->members(), name, found);
}

/* "A class name or enumeration name can be hidden by the name of a
   variable, data member, function, or enumerator declared in the same
   scope." */
bool NameLookup::hides(Declaration d, Declaration type)
{
    return (type.as_class() || type.as_enumeration()) && hides(d);
}

bool NameLookup::hides(Declaration d)
{
    return function_or_template(d) || d.as_variable() || d.as_data_member() ||
           d.as_enumerator();
}

/* [namespace.udir]/6: "If name lookup finds a declaration for a name in two
   different namespaces, and the declarations do not declare the same entity
   and do not declare functions, the use of the name is ill-formed." (clang's
   words) */
Analysed<LookupResult>
NameLookup::together(const ScratchFrame<Declaration> &found, Name name,
                     Location at)
{
    if (found.empty())
        return LookupResult();
    bool functions = true;
    for (Declaration d : found)
        functions = functions && function_or_template(LookupEntry(d).target());
    if (functions || found.size() == 1)
        return context.found_together(found.span());
    Failed failed = context.ill_formed(at, "namespace.udir",
                                       "reference to '{}' is ambiguous", name);
    for (Declaration d : found) {
        Declaration target = LookupEntry(d).target();
        context.note(target.where(), "candidate found by name lookup is '{}'",
                     target);
    }
    return failed;
}

/* [basic.lookup.argdep]/2: "If an associated namespace is an inline
   namespace ([namespace.def]), its enclosing namespace is also included in
   the set.  If an associated namespace directly contains inline
   namespaces, those inline namespaces are also included in the set." */
} // namespace cplusplus::sema

} // extern "C++"
