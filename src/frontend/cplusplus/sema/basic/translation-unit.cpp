/*
 * translation-unit.cpp: [basic.link] Program and linkage: the translation unit.
 *
 *     translation-unit:
 *         declaration-seq_opt
 *         global-module-fragment_opt module-declaration declaration-seq_opt private-module-fragment_opt
 *
 * [basic.link]/1: "A translation unit consists of a sequence of
 * declarations."
 */
#include "../../cplusplus-internal.h"
#include "frontend/cplusplus/sema.h"

namespace cplusplus
{

/* [basic.type.qualifier]/3: "An array type whose elements are
   cv-qualified is also considered to have the same cv-qualifications as its
   elements." */
Qualifiers cv_of(const types &table, qualified_type t)
{
    const type &record = table[t.unqualified()];
    if (record.kind == type::Kind::array)
        return cv_of(table, record.operand);
    return t.cv();
}
namespace
{

/* [basic.link]/11: "declarations for an array object can specify array
   types that differ by the presence or absence of a major array bound" */
bool differ_in_major_bound(const types &table, qualified_type a,
                           qualified_type b)
{
    const type &x = table[a.unqualified()];
    const type &y = table[b.unqualified()];
    return x.kind == type::Kind::array && y.kind == type::Kind::array &&
           x.operand == y.operand && x.bound_known != y.bound_known;
}
} // namespace

/* [over.load]/3, [dcl.fct]/4: whether two function types have the same
   parameter-type-list */
bool same_parameters(const types &table, type_index a, type_index b)
{
    const type &x = table[a];
    const type &y = table[b];
    if (x.variadic != y.variadic || x.parameter_count != y.parameter_count)
        return false;
    for (uint32_t i = 0; i < x.parameter_count; i++)
        if (!(table.parameters(a)[i] == table.parameters(b)[i]))
            return false;
    return true;
}

/* [basic.link]/4.3: an unnamed class without a typedef name for linkage
   purposes ([dcl.typedef]/9), or an array of one */
bool semantic_analysis::unnamed_class_object(qualified_type t) const
{
    entity_index k = element_class(t);
    return is_class_entity(k) && !entity_table[k].name &&
           !entity_table[k].details().linkage_name;
}

/*
 * [impl.clang] (clang's VisibleNoLinkage): a specialization whose type is
 * made of local classes or closure types of inline or templated functions
 * has no linkage (here internal: instantiation.cpp), but every translation
 * unit that defines the function names the same specialization; clang
 * gives it its template's linkage (CXX/basic/basic.link/p8.cpp).  An
 * explicit specialization's linkage is its own declaration's
 * ([temp.expl.spec]; static on it is ignored with a warning, but the
 * variable stays local, as clang).
 */
bool semantic_analysis::specialization_visible(entity_index e) const
{
    const entity &x = entity_table[e];
    return (x.kind == entity::Kind::function ||
            x.kind == entity::Kind::variable) &&
           x.instantiation && x.linkage_of_name == entity::Linkage::internal &&
           !instantiations.at_index(x.instantiation.index())
                .explicit_specialization &&
           entity_table[specialized_template(e)].linkage_of_name ==
               entity::Linkage::external &&
           !unit_local(e) && !type_without_external_linkage(x.type, true, true);
}

/* [basic.link]/4: whether a template argument names an entity that no
   other translation unit can name: a type without external linkage, the
   address of a function or object of internal linkage, such a template, or
   a pack with one of these */
semantic_analysis::UnitLocalQuery::UnitLocalQuery(const semantic_analysis &a)
    : analysis(a)
{
    analysis.unit_local_depth++;
}

semantic_analysis::UnitLocalQuery::~UnitLocalQuery()
{
    if (--analysis.unit_local_depth)
        return;
    for (entity_index e : analysis.unit_local_touched)
        analysis.unit_local_memo[e.index()] = 0;
    analysis.unit_local_touched.clear();
}

bool semantic_analysis::argument_unit_local(const template_argument &a) const
{
    UnitLocalQuery query(*this);
    switch (a.kind) {
    case template_argument::kind_t::type:
        return type_without_external_linkage(a.type, true, true);
    case template_argument::kind_t::value:
        if (a.template_entity || !a.value)
            return false;
        if (type_table[a.type.unqualified()].kind !=
                type::Kind::pointer_to_member &&
            type_table[a.type.unqualified()].kind != type::Kind::class_type &&
            !address_parameter_type(a.type))
            return false;
        {
            entity_index named = entity_index_in(a.value);
            /* [impl.clang] (a local static of a function no other
               translation unit defines, neither inline nor a
               specialization: clang keeps the specialization to this
               unit) */
            if (entity_table[named].kind == entity::Kind::variable &&
                !entity_table[named].automatic) {
                entity_index owner = enclosing_function(entity_table, named);
                if (owner && !entity_table[owner].instantiation &&
                    (!entity_table[owner].inline_ ||
                     entity_table[owner].linkage_of_name ==
                         entity::Linkage::internal))
                    return true;
            }
            return entity_table[named].linkage_of_name ==
                       entity::Linkage::internal ||
                   unit_local(named);
        }
    case template_argument::kind_t::template_name: {
        if (a.template_entity)
            return false;
        entity_index named = entity_index_in(a.value);
        return entity_table[named].linkage_of_name ==
                   entity::Linkage::internal ||
               unit_local(named);
    }
    case template_argument::kind_t::pack:
        /* (a pack's elements are not packs; one still standing for a
           template parameter pack has no elements here) */
        if (a.template_entity)
            return false;
        for (uint32_t k = 0; k < a.count; k++) {
            const template_argument &element = pack_arguments[a.value + k];
            if (element.kind != template_argument::kind_t::pack &&
                argument_unit_local(element))
                return true;
        }
        return false;
    }
    return false;
}

/*
 * [basic.link]/4, [impl.clang]: whether e is of one translation unit though
 * its own declaration does not say so: it, or a class or function it is
 * declared in, is a specialization with such an argument, a closure type of
 * namespace scope that no inline variable's initializer has, or a function
 * of internal linkage.  Its symbols are local: another unit's of the same
 * name (a $_0, a _GLOBAL__N_1) is another entity.
 */
bool semantic_analysis::unit_local(entity_index e) const
{
    UnitLocalQuery query(*this);
    uint32_t i = e.index();
    while (unit_local_memo.size() <= i)
        unit_local_memo.append(0);
    if (unit_local_memo[i])
        return unit_local_memo[i] == 2;
    bool local = unit_local_uncached(e);
    unit_local_memo[i] = 1;
    if (local)
        unit_local_memo[i] = 2;
    unit_local_touched.append(e);
    return local;
}

uint8_t
semantic_analysis::default_argument_closure_context(entity_index function) const
{
    if (!function || !entity_table[function].instantiation)
        return 0;
    entity_index pattern = specialized_template(function);
    if (!pattern)
        return 0;
    entity_index owner = entity_table[pattern].enclosing;
    if (!owner || entity_table[owner].kind != entity::Kind::class_type ||
        entity_table[owner].instantiation)
        return 0;
    SyntaxRef definition = template_definition(pattern);
    if (!definition)
        return 0;
    for (uint32_t d = entity_table[owner].first_declaration; d;
         d = entity_table.declaration(d).next) {
        SyntaxRef inside = entity_table.declaration(d).node;
        if (inside.first_token() <= definition.first_token() &&
            definition.end_token() <= inside.end_token())
            return 0;
    }
    if (entity_table[pattern].inline_ &&
        !entity_table[pattern].inline_for_linkage)
        return 1;
    /* (inline written on the definition, outside the class) */
    while (definition.is(syntax_kind::template_declaration) &&
           definition.back().is_node())
        definition = definition.back();
    for (SyntaxElement part : definition.elements())
        if (part.is(syntax_kind::decl_specifier_seq))
            for (SyntaxElement specifier : part.elements())
                if (specifier.keyword() == standard_keyword::inline_)
                    return 1;
    return 2;
}

bool semantic_analysis::unit_local_uncached(entity_index e) const
{
    for (entity_index k = e; k; k = entity_table[k].enclosing) {
        const entity &x = entity_table[k];
        if (x.kind == entity::Kind::class_type &&
            !x.details().closure_variable) {
            bool namespace_scope =
                !x.enclosing || entity_table[x.enclosing].kind ==
                                    entity::Kind::namespace_entity;
            if (x.details().lambda && namespace_scope)
                return true;
            /* a local class or closure type of a function that no other
               translation unit defines too */
            if (enclosing_function(entity_table, k) &&
                !visible_local_class(entity_table, k))
                return true;
        }
        /* (a specialization of a static function template is internal as
           its template is; its own linkage may be its arguments') */
        if (x.kind == entity::Kind::function && k != e) {
            entity_index declared = k;
            if (x.instantiation)
                declared = specialized_template(k);
            if (entity_table[declared].linkage_of_name ==
                entity::Linkage::internal)
                return true;
        }
        if (!x.instantiation)
            continue;
        const instantiation_record &made = instantiations[x.instantiation];
        for (uint32_t i = 0; i < made.argument_count; i++)
            if (argument_unit_local(
                    template_arguments[made.first_argument + i]))
                return true;
    }
    return false;
}

/* [basic.link]/4: a class or enumeration of an unnamed namespace has
   internal linkage, an unnamed one without a typedef name for linkage
   purposes and a local one none ([basic.link]/8): whether t is such a
   type or compounded from one; with visible, a local class or closure
   type that visible_local_class() names in other translation units does
   not count */
bool semantic_analysis::type_without_external_linkage(qualified_type t,
                                                      bool visible,
                                                      bool arguments) const
{
    UnitLocalQuery query(*this);
    const struct type &record = type_table[t.unqualified()];
    switch (record.kind) {
    case type::Kind::class_type:
    case type::Kind::enumeration: {
        const entity &x = entity_table[record.entity];
        if (x.kind != entity::Kind::class_type &&
            x.kind != entity::Kind::enumeration)
            return false;
        if (visible && x.linkage_of_name == entity::Linkage::none &&
            visible_local_class(entity_table, record.entity) &&
            !unit_local(record.entity))
            return false;
        /* (also a member class of a unit's own specialization, and a
           closure type of namespace scope) */
        if (arguments && unit_local(record.entity))
            return true;
        if (x.linkage_of_name != entity::Linkage::external)
            return true;
        /* [basic.link]/4: an unnamed enumeration of namespace scope with
           no typedef name for linkage purposes has no name another
           translation unit could write (for a template argument) */
        if (arguments && !x.name && !x.details().linkage_name &&
            !x.details().lambda &&
            (!x.enclosing ||
             entity_table[x.enclosing].kind == entity::Kind::namespace_entity))
            return true;
        /* [basic.link]/4 (clang's template argument list linkage): a class
           template specialization has the weakest linkage of its template
           arguments (overloaded<closure type of main>): unit_local above
           asked them already */
        return false;
    }
    case type::Kind::pointer:
    case type::Kind::array:
    case type::Kind::lvalue_reference:
    case type::Kind::rvalue_reference:
    case type::Kind::block_pointer:
        return type_without_external_linkage(record.operand, visible,
                                             arguments);
    case type::Kind::function: {
        checked_span<const qualified_type> parameters =
            type_table.parameters(t.unqualified());
        for (uint32_t i = 0; i < record.parameter_count; i++)
            if (!parameter_repeats(parameters, i) &&
                type_without_external_linkage(parameters[i], visible,
                                              arguments))
                return true;
        return type_without_external_linkage(record.operand, visible,
                                             arguments);
    }
    case type::Kind::pointer_to_member:
        return type_without_external_linkage(entity_table[record.entity].type,
                                             visible, arguments) ||
               type_without_external_linkage(record.operand, visible,
                                             arguments);
    default:
        return false;
    }
}

/*
 * [dcl.init]/7: "A class type T is const-default-constructible if
 * default-initialization of T would invoke a user-provided constructor of T
 * (not inherited from a base class) or if (7.4) each direct non-variant
 * non-static data member M of T has a default member initializer or, if M
 * is of class type X (or array thereof), X is const-default-constructible,
 * (7.5) if T is a union with at least one non-static data member, exactly
 * one variant member has a default member initializer, (7.6) if T is not a
 * union, for each anonymous union member with at least one non-static data
 * member (if any), exactly one non-static data member has a default member
 * initializer, and (7.7) each potentially constructed base class of T is
 * const-default-constructible."  A union's default member initializers
 * (7.5) and anonymous union members (7.6) are not told apart.
 */
bool semantic_analysis::const_default_constructible(entity_index c) const
{
    const entity &x = entity_table[c];
    for (entity_index k : constructors_of(x))
        if (!entity_table[k].implicit &&
            type_table[entity_table[k].type.unqualified()].parameter_count ==
                entity_table[k].details().default_arguments)
            return true;
    /* a constructor template callable without arguments, its parameters
       a pack or defaulted, is user-provided too */
    const record_chains &held = held_templates();
    for (uint32_t t = held.first(x.details().constructor_templates);
         x.details().constructor_templates && t; t = held.after(t)) {
        const function_template &f =
            function_templates[template_ref::from_number(t)];
        qualified_type of = entity_table[f.entity].type;
        uint32_t required = type_table[of.unqualified()].parameter_count;
        if (required &&
            type_table[type_table.parameters(of.unqualified())[required - 1]
                           .unqualified()]
                    .kind == type::Kind::pack_expansion)
            required--;
        if (required <= f.default_arguments)
            return true;
    }
    if (x.union_ && x.member_count)
        return false;
    for (entity_index member_index : members_of(x)) {
        const entity &m = entity_table[member_index];
        /* an unnamed bit-field is not a member ([class.bit]/2) */
        if (m.bit_field && !m.name)
            continue;
        /* (7.4): "each direct non-variant non-static data member
           M of T has a default member initializer or ..." */
        if (m.details().default_initializer && !x.union_)
            continue;
        entity_index member = member_index;
        const struct type &own = type_table[m.type.unqualified()];
        if (!x.union_ && own.kind == type::Kind::class_type &&
            entity_table[own.entity].details().anonymous_object == member &&
            entity_table[own.entity].union_) {
            /* (7.6): an anonymous union member has an initialized member */
            if (variant_initialized(member))
                continue;
            return false;
        }
        qualified_type t = m.type;
        while (type_table[t.unqualified()].kind == type::Kind::array)
            t = type_table[t.unqualified()].operand;
        if (type_table[t.unqualified()].kind != type::Kind::class_type ||
            !const_default_constructible(type_table[t.unqualified()].entity))
            return false;
    }
    for (entity_index base : bases_of(x)) {
        const entity &b = entity_table[base];
        if (!const_default_constructible(
                type_table[b.type.unqualified()].entity))
            return false;
    }
    return true;
}

/*
 * A name declared at namespace scope by declaration, or declared again
 * ([basic.scope.namespace]/1: "The declarative region of a
 * namespace-definition is its namespace-body.  Entities declared in a
 * namespace-body are said to be members of the namespace").  definition is whether the declaration is a function-definition;
 * an object declaration is a definition unless it is extern ([basic.def]/2:
 * "it contains the extern specifier or a linkage-specification and neither
 * an initializer nor a function-body"); a typedef declaration is none.
 */
analysis_result semantic_analysis::declare(
    SyntaxRef declaration, token_index id, entity::Kind kind,
    qualified_type type, const specified &s, exception_specification exceptions,
    bool definition, bool initialized, entity_index &declared_entity)
{
    declared_entity = 0;
    if (kind != entity::Kind::typedef_name) {
        VTRY(r, misplaced_function_qualifiers(declaration, type, false));
    }
    if (variable_instantiating && kind == entity::Kind::variable)
        return declare_variable_specialization(declaration, type, s,
                                               declared_entity);
    if (instantiating && kind == entity::Kind::function)
        return declare_specialization(declaration, id, type, s, exceptions,
                                      declared_entity);
    if (kind == entity::Kind::function)
        exceptions = resolved_exceptions(exceptions, type, s.gnu_flags);
    uint32_t name = tokens.identifier(id);
    entity_index scope = current_scope;
    entity_index prior = 0;
    bool qualified = qualified_declarator;
    if (qualified) {
        /* a typedef-name is no member a qualified declarator-id declares
           again ([dcl.meaning]/1 has a function or variable in mind):
           clang's error, by a rule C++20 does not word */
        if (kind == entity::Kind::typedef_name)
            return not_supported_because(
                declaration, "dcl.meaning",
                "a typedef declared with a qualified declarator-id");
        scope = qualified_scope;
        /* [namespace.memdef]/2: "Members of a named namespace can also be
           defined outside that namespace by explicit qualification of the
           name being defined, provided that the entity being defined was
           already declared in the namespace and the definition appears
           after the point of declaration in a namespace that encloses the
           declaration's namespace." */
        if (!namespace_encloses(current_scope, scope))
            return ill_formed_at_token(id,
                                       "a member of a namespace defined "
                                       "outside it shall be defined in a "
                                       "namespace that encloses the "
                                       "declaration's namespace",
                                       "namespace.memdef");
        /* in its own namespace: clang's extra qualification, an error or a
           warning by the kind of member */
        if (current_scope == scope)
            return not_supported_because(
                declaration, "dcl.meaning",
                "a qualified declarator-id in the namespace it names");
        /* [dcl.meaning]/1: "the declaration shall refer to a previously
           declared member of the class or namespace to which the qualifier
           refers (or, in the case of a namespace, of an element of the
           inline namespace set of that namespace) ... the member shall not
           merely have been introduced by a using-declaration in the scope
           of the class or namespace nominated by the nested-name-specifier
           of the declarator-id" */
        /* a function of a name a function template holds too (declared
           above, template_name_functions): the one with these parameters */
        entity_index beside_template = 0;
        entity_index holder = entity_table.find(scope, name);
        if (kind == entity::Kind::function && holder &&
            entity_table[holder].kind == entity::Kind::none &&
            entity_table[holder].held_by_template)
            for (const template_name_function &x : template_name_functions)
                if (x.name == holder &&
                    entity_table[x.function].enclosing == scope &&
                    same_parameters(type_table,
                                    entity_table[x.function].type.unqualified(),
                                    type.unqualified()))
                    beside_template = x.function;
        lookup_result found;
        if (!beside_template)
            found = lookup_in_namespace(scope, name, lookup_filter::any);
        if (beside_template) {
            prior = beside_template;
        } else if (found.ambiguous || found.unknown || !found.entity) {
            /* [dcl.meaning]/1: no member of the name at all (none a friend
               or block-scope declaration declared either, which lookup
               does not find, [namespace.memdef]/3) is no previously
               declared member */
            bool unbound = false;
            for (entity_index e : block_declared)
                if (entity_table[e].enclosing == scope &&
                    entity_table[e].name == name)
                    unbound = true;
            if (!found.ambiguous && !found.unknown && !unbound)
                return ill_formed_at_token(
                    id,
                    "a qualified declarator-id shall refer to a previously "
                    "declared member of the namespace to which the "
                    "qualifier refers",
                    "dcl.meaning");
            /* one not found may be a friend's, declared in a class
               ([namespace.memdef]/3) */
            return not_supported_because(
                declaration, "dcl.meaning",
                "a qualified declaration of a name not found unambiguously");
        } else {
            prior = found.entity;
            entity_index in = entity_table[prior].enclosing;
            if (entity_table.find(found.found_in, name) != prior ||
                found.found_in != in)
                /* named by a using-declaration there, or found through a
               using-directive */
                return not_supported_because(
                    declaration, "dcl.meaning",
                    "a qualified redeclaration through a "
                    "using declaration or directive");
            for (entity_index y = in; y != scope; y = entity_table[y].enclosing)
                if (!y || !entity_table[y].inline_)
                    return ill_formed_at_token(
                        id,
                        "the nested-name-specifier of a declarator-id shall "
                        "nominate the namespace the declared name is a "
                        "member of (not one of a nested namespace)",
                        "dcl.meaning");
            scope = in;
        }
    } else {
        prior = entity_table.find(scope, name);
        /* [basic.link]/7: a member of the namespace declared in a block before,
           whose name was not bound: this declaration is of that entity, and
           binds the name */
        if (!prior && is_namespace(scope) &&
            (kind == entity::Kind::function || kind == entity::Kind::variable))
            for (entity_index e : block_declared)
                if (entity_table[e].enclosing == scope &&
                    entity_table[e].name == name &&
                    (kind != entity::Kind::function ||
                     entity_table[e].kind != entity::Kind::function ||
                     same_parameters(type_table,
                                     entity_table[e].type.unqualified(),
                                     type.unqualified()))) {
                    /* [dcl.array]/8: a bound given in the block is not
                       this scope's: the entity has this declaration's type
                       (a definition's initializer then completes it) */
                    if (!(entity_table[e].type == type) &&
                        differ_in_major_bound(type_table, entity_table[e].type,
                                              type))
                        entity_table[e].type = type;
                    prior = e;
                    entity_table.bind(scope, name, e);
                }
        /* [dcl.link]/7: "Two declarations for a function with C language
           linkage with the same function name (ignoring the namespace names
           that qualify it) that appear in different namespace scopes refer
           to the same function.  Two declarations for a variable with C
           language linkage with the same name (ignoring the namespace names
           that qualify it) that appear in different namespace scopes refer
           to the same variable." */
        /* [dcl.link]/7: "An entity with C language linkage shall not be
           declared with the same name as a variable in global scope, unless
           both declarations denote the same entity" (a global variable of
           C language linkage is the variable this one redeclares) */
        if (c_language && scope && is_namespace(scope) &&
            (kind == entity::Kind::function || kind == entity::Kind::variable))
            if (entity_index g = entity_table.find(0, name))
                if (entity_table[g].kind == entity::Kind::variable &&
                    !(kind == entity::Kind::variable &&
                      entity_table[g].c_language_linkage))
                    return ill_formed_at_token(
                        id,
                        "an entity with C language linkage shall not be "
                        "declared with the same name as a variable in "
                        "global scope",
                        "dcl.link");
        if (!prior && c_language && is_namespace(scope) &&
            (kind == entity::Kind::function || kind == entity::Kind::variable))
            if (entity_index e = entity_table.find_c_linkage(name, kind)) {
                const entity &x = entity_table[e];
                /* [impl.clang] the library function a builtin declares
                   implicitly is noexcept, and a declaration of the
                   library's name without noexcept is of it */
                bool library = x.gnu_flags.has(GnuFlag::library_function);
                if (!(x.type == type) &&
                    !(library && differ_in_exceptions(x.type, type)))
                    return not_supported_because(
                        declaration, "dcl.link",
                        "a C language linkage redeclaration with another type");
                prior = e;
                entity_table.bind(scope, name, e);
            }
    }
    /* [dcl.typedef]/3: "In a given non-class scope, a typedef specifier
       can be used to redeclare the name of any type declared in that scope
       to refer to the type to which it already refers": typedef struct s
       { ... } s; the name still finds the class or enumeration */
    if (prior && kind == entity::Kind::typedef_name &&
        (entity_table[prior].kind == entity::Kind::class_type ||
         entity_table[prior].kind == entity::Kind::enumeration) &&
        type == entity_table[prior].type) {
        declared_entity = prior;
        /* the declarator is the class's name again (vref's bindings) */
        bind_used(id, prior);
        return analysis_result::well_formed;
    }
    /* a name a using-declaration brought into the scope ([namespace.udecl]/12:
       "Since a using-declaration is a declaration, the restrictions on
       declarations of the same name in the same declarative region also apply
       to using-declarations"): a function beside functions is an overload, the
       rest conflicts or hides */
    bool joined_set = false;
    if (prior && !qualified && entity_table.bound_by_using(scope, name)) {
        if (c_language && is_namespace(scope) &&
            kind == entity::Kind::function &&
            entity_table[prior].kind == entity::Kind::none &&
            entity_table[prior].held_by_template &&
            function_template_of(prior)) {
            if (entity_index e = entity_table.find_c_linkage(name, kind)) {
                const entity &x = entity_table[e];
                bool library = x.gnu_flags.has(GnuFlag::library_function);
                if (x.type == type ||
                    (library && differ_in_exceptions(x.type, type))) {
                    bool present = false;
                    for (const template_name_function &f :
                         template_name_functions)
                        if (f.name == prior && f.function == e) {
                            present = true;
                            break;
                        }
                    if (!present)
                        template_name_functions.append(
                            {.name = prior, .function = e});
                    entity_table.add_declaration(e, declaration);
                    declared_entity = e;
                    return analysis_result::well_formed;
                }
            }
        }
        /* [namespace.udecl]/14: "If a function declaration in namespace
           scope or block scope has the same name and parameter-type-list as
           a function introduced by a using-declaration, and the declarations
           do not declare the same function, the program is ill-formed."  A
           function template is not such a function: a function of other
           parameters, or one beside only templates, is another overload of
           the set, which this scope now holds by itself */
        /* [basic.scope.declarative]/4: a variable or function beside the
           enumerator a using-declaration introduced: not the same entity,
           not all functions */
        if (entity_table[prior].kind == entity::Kind::enumerator &&
            (kind == entity::Kind::variable || kind == entity::Kind::function))
            return ill_formed_at_token(id,
                                       "a declaration conflicts with the "
                                       "target of a using-declaration in its "
                                       "scope",
                                       "basic.scope.declarative");
        if (analysis_result conflict =
                using_function_conflict(id, prior, scope, kind, type);
            conflict != analysis_result::well_formed)
            return conflict;
        bool join = kind == entity::Kind::function && is_namespace(scope) &&
                    entity_table[prior].kind == entity::Kind::none &&
                    entity_table[prior].held_by_template &&
                    function_template_of(prior);
        if (join) {
            const record_chains &chains = held_templates();
            for (uint32_t i = chains.first(prior); i; i = chains.after(i))
                if (function_templates[template_ref::from_number(i)].name ==
                        prior &&
                    function_templates[template_ref::from_number(i)].unusable)
                    join = false;
        }
        if (join)
            for (const template_name_function &x : template_name_functions)
                /* (a function of this scope itself, declared before the
                   using-declaration, is redeclared, not conflicted with) */
                if (x.name == prior &&
                    entity_table[x.function].enclosing != scope &&
                    same_parameters(type_table,
                                    entity_table[x.function].type.unqualified(),
                                    type.unqualified()))
                    join = false;
        if (!join)
            return not_supported_because(
                declaration, "namespace.udecl",
                "a declaration conflicting with a name introduced elsewhere");
        if (entity_table[prior].enclosing != scope) {
            entity_index held =
                entity_table.make(entity::Kind::none, name, scope);
            entity_table[held].held_by_template = true;
            for (size_t i = 0, k = function_templates.size(); i < k; i++)
                if (function_templates.at_index(i).name == prior) {
                    function_template copy = function_templates.at_index(i);
                    copy.name = held;
                    function_templates.append(copy);
                }
            for (size_t i = 0, k = template_name_functions.size(); i < k; i++)
                if (template_name_functions[i].name == prior)
                    template_name_functions.append(
                        {.name = held,
                         .function = template_name_functions[i].function});
            entity_table.bind(scope, name, held);
            prior = held;
        }
        joined_set = true;
    }
    /* [basic.scope.hiding]/2: "If a class name or enumeration name and a
       variable, data member, function, or enumerator are declared in the same
       declarative region (in any order) with the same name ..., the class or
       enumeration name is hidden wherever the variable, data member, function,
       or enumerator name is visible." */
    entity_index hides = 0;
    if (prior && (entity_table[prior].kind == entity::Kind::class_type ||
                  entity_table[prior].kind == entity::Kind::enumeration)) {
        /* [dcl.typedef]/6: a typedef-name declared again "to refer to the
           type to which it already refers" only; a class or enumeration
           of that name in the scope, and a typedef of a fundamental type,
           conflict ([basic.scope.declarative]/4) */
        if (kind == entity::Kind::typedef_name && !qualified &&
            entity_table[prior].enclosing == scope &&
            type_table[type.unqualified()].kind == type::Kind::fundamental)
            return ill_formed_at_token(
                id,
                "a typedef-name can be redeclared only to refer to the type "
                "to which it already refers",
                "dcl.typedef");
        if (kind == entity::Kind::typedef_name || qualified ||
            entity_table[prior].enclosing != scope)
            /* a typedef-name for another type: [dcl.typedef]/6 */
            return not_supported_because(
                declaration, "basic.scope.hiding",
                "a declaration hiding a class or enum name in this way");
        hides = prior;
        prior = 0;
    }
    declaration_hides = hides;
    bool block = !is_namespace(scope);
    if (block) {
        /* [dcl.inline]/4: "The inline specifier shall not appear on a block
           scope declaration" */
        if (s.inline_)
            return ill_formed_at_token(id,
                                       "the inline specifier shall not "
                                       "appear on a block scope declaration",
                                       "dcl.inline");
        /* a block-scope declaration of a function, or of a variable with
           extern: it declares a member of the namespace ([basic.link]/6) */
        if (kind == entity::Kind::function ||
            (s.extern_ && kind == entity::Kind::variable)) {
            if (hides)
                return not_supported_because(declaration, "basic.scope.hiding",
                                             "a block function or extern that "
                                             "hides a class or enum name");
            return declare_in_block_with_linkage(declaration, id, kind, type, s,
                                                 initialized, declared_entity);
        }
        if (s.extern_)
            return not_supported_because(
                declaration, "basic.link",
                "a block-scope extern declaration of this kind of entity");
    }
    /* [dcl.array]/8: "if there is a preceding declaration of the entity in
       the same scope in which the bound was specified, an omitted array
       bound is taken to be the same as in that earlier declaration" */
    if (prior && kind == entity::Kind::variable &&
        entity_table[prior].kind == kind &&
        type_table[type.unqualified()].kind == type::Kind::array &&
        !type_table[type.unqualified()].bound_known &&
        differ_in_major_bound(type_table, entity_table[prior].type, type))
        type = entity_table[prior].type;
    const struct type record = type_table[type.unqualified()];
    bool is_reference = record.kind == type::Kind::lvalue_reference ||
                        record.kind == type::Kind::rvalue_reference;
    if (kind == entity::Kind::variable) {
        /* [basic.def]/2: a declaration is a definition unless "it
           contains the extern specifier ... and neither an initializer nor
           a function-body" */
        definition = !s.extern_ || initialized;
        /* [ext:microsoft_declspec] dllimport (ignored on clang's target)
           still makes a declaration without an initializer a
           non-definition */
        if ((s.gnu_flags.has(GnuFlag::dllimport) || declarator_dllimport) &&
            !initialized)
            definition = false;
        /* [dcl.link]/7: "A declaration directly contained in a
           linkage-specification is treated as if it contains the extern
           specifier ([dcl.stc]) for the purpose of determining the linkage
           of the declared name and whether it is a definition." */
        if (linkage_without_braces && !block)
            definition = initialized;
        /* [dcl.ref]/5: "The declaration of a reference shall contain an
           initializer except when the declaration contains an explicit
           extern specifier" */
        if (is_reference && !s.extern_ && !initialized)
            return ill_formed_at_token(id,
                                       "the declaration of a reference shall "
                                       "contain an initializer except when "
                                       "the declaration contains an explicit "
                                       "extern specifier",
                                       "dcl.ref");
        bool is_void = record.kind == type::Kind::fundamental &&
                       record.fundamental == fundamental_type::void_;
        /* [basic.def]/5: "In the definition of an object, the type of that
           object shall not be an incomplete type" */
        if (definition && !initialized &&
            (is_void ||
             (record.kind == type::Kind::array && !record.bound_known)))
            return ill_formed_at_token(id,
                                       "in the definition of an object, the "
                                       "type of that object shall not be an "
                                       "incomplete type",
                                       "basic.def");
        /* an extern object of type cv void: clang's error, a rule not found
           yet */
        if (is_void)
            return not_supported_because(declaration, "basic.types",
                                         "an extern object of type void");
        /* [basic.def]/5: "In the definition of an object, the type of that
           object shall not be ... an abstract class type, or a (possibly
           multi-dimensional) array thereof" (a declaration that is no
           definition: clang's error too, from no rule found yet) */
        if (abstract_class(type)) {
            if (!definition)
                return not_supported_because(
                    declaration, "class.abstract",
                    "a declaration of an object of abstract class type");
            return ill_formed_at_token(id,
                                       "in the definition of an object, the "
                                       "type of that object shall not be an "
                                       "abstract class type",
                                       "basic.def");
        }
        if (record.kind == type::Kind::class_type) {
            require_complete(record.entity);
            if (definition && !entity_table[record.entity].details().size &&
                entity_table[record.entity].instantiation &&
                !entity_table[record.entity].defined) {
                /* [temp.inst]/2: a class template specialization named before
                   its template was defined (e.g. through a typedef) is
                   implicitly instantiated when an object of it is defined */
                uint32_t k = entity_table[record.entity].instantiation.index();
                entity_index t = instantiations.at_index(k).template_entity;
                template_ref ct = entity_table[t].template_record;
                if (ct && !instantiations.at_index(k).defining) {
                    entity_index done = record.entity;
                    /* (a copy: instantiate_class may grow template_arguments) */
                    owned_array<template_argument> arguments;
                    for (uint32_t i = 0;
                         i < instantiations.at_index(k).argument_count; i++)
                        arguments.append(
                            template_arguments[instantiations.at_index(k)
                                                   .first_argument +
                                               i]);
                    VTRY(ir,
                         instantiate_class(
                             declaration, ct, arguments.data(),
                             instantiations.at_index(k).argument_count, done));
                }
            }
            const entity &c = entity_table[record.entity];
            if (c.kind != entity::Kind::class_type) {
                /* a class whose definition was not analysed: a lazily
                   declared specialization whose definition failed says why
                   (its instantiation's own refusal, [temp.inst]) */
                if (c.instantiation &&
                    instantiations[c.instantiation].class_ill_formed)
                    return ill_formed(declaration,
                                      "the class specialization this "
                                      "declaration needs is ill-formed",
                                      "temp.inst");
                analysis_result refused =
                    not_supported(declaration, "class.pre");
                if (c.instantiation &&
                    instantiations[c.instantiation].has_failure)
                    instantiation_detail(
                        instantiations[c.instantiation].failure);
                return refused;
            }
            /* [basic.def]/5 */
            if (definition && !c.details().size)
                return ill_formed_at_token(id,
                                           "in the definition of an object, "
                                           "the type of that object shall "
                                           "not be an incomplete type",
                                           "basic.def");
        }
        /* [dcl.init]/7: "If a program calls for the default-initialization
           of an object of a const-qualified type T, T shall be a
           const-default-constructible class type or array thereof." */
        bool user_default = false;
        qualified_type element = type;
        while (type_table[element.unqualified()].kind == type::Kind::array)
            element = type_table[element.unqualified()].operand;
        if (type_table[element.unqualified()].kind == type::Kind::class_type)
            user_default = const_default_constructible(
                type_table[element.unqualified()].entity);
        if (definition && !initialized && !user_default &&
            cv_of(type_table, type).has(cv_const))
            return ill_formed_at_token(id,
                                       "the default-initialization of an "
                                       "object of a const-qualified type "
                                       "needs a const-default-constructible "
                                       "class type",
                                       "dcl.init");
    }
    if (kind == entity::Kind::typedef_name && definition)
        return not_supported_because(declaration, "dcl.fct.def.general",
                                     "a typedef that has a function body");
    /* [dcl.typedef]/9: "If the typedef declaration defines an unnamed
       class (or enumeration), the first typedef-name declared by the
       declaration to be that class type (or enumeration type) is used to
       denote the class type (or enumeration type) for linkage purposes
       only": the declaration defines it (a class-specifier or
       enum-specifier among its decl-specifiers), not one naming it through
       another type (googletest's `typedef T T1;` in UniversalPrint<T> for
       an unnamed enumeration of LLVM's ELF.h) */
    if (kind == entity::Kind::typedef_name && !type.cv() && s.declares_class &&
        (record.kind == type::Kind::class_type ||
         record.kind == type::Kind::enumeration)) {
        entity &c = entity_table[record.entity];
        if (!c.name && !c.details().linkage_name) {
            entity_table.set(c, &entity_details::linkage_name, name);
            c.linkage_of_name = entity::Linkage::external;
            /* (and its unnamed member classes have it now,
               class_specifier) */
            for (entity_index k = record.entity + 1;
                 k.index() < entity_table.size(); k++) {
                entity &m = entity_table[k];
                if (m.kind == entity::Kind::class_type && !m.name &&
                    !m.details().linkage_name && !m.details().lambda &&
                    m.enclosing &&
                    entity_table[m.enclosing].kind ==
                        entity::Kind::class_type &&
                    entity_table[m.enclosing].linkage_of_name ==
                        entity::Linkage::external)
                    m.linkage_of_name = entity::Linkage::external;
            }
        }
    }
    if (kind != entity::Kind::function && s.inline_ &&
        kind != entity::Kind::variable)
        return not_supported_because(
            declaration, "dcl.inline",
            "inline on a declaration of neither a function nor a variable");
    /* [basic.link]/3: "A name having namespace scope has internal linkage
       if it is the name of a variable, variable template, function, or
       function template that is explicitly declared static; or a
       non-template variable of non-volatile const-qualified type, unless it
       is explicitly declared extern, or it is inline or exported, or it was
       previously declared and the prior declaration did not have internal
       linkage" */
    entity::Linkage implied = entity::Linkage::external;
    if (kind == entity::Kind::typedef_name)
        implied = entity::Linkage::none;
    else if (s.static_)
        implied = entity::Linkage::internal;
    Qualifiers cv = cv_of(type_table, type);
    /* [dcl.link]/7: a declaration directly contained in a
       linkage-specification without braces is treated as if it contains
       the extern specifier "for the purpose of determining the linkage of
       the declared name", so a const variable of it keeps external
       linkage */
    bool const_object = kind == entity::Kind::variable && cv.has(cv_const) &&
                        !cv.has(cv_volatile) && !s.extern_ && !s.inline_ &&
                        !linkage_without_braces;
    if (block)
        return declare_local(declaration, id, kind, type, s, declared_entity);
    /* [basic.link]/4: "An unnamed namespace or a namespace declared
       directly or indirectly within an unnamed namespace has internal
       linkage. ... A name having namespace scope that has not been given
       internal linkage above and that is the name of a variable; or a
       function; ... has its linkage determined as follows: if the enclosing
       namespace has internal linkage, the name has internal linkage" */
    bool in_unnamed = within_unnamed_namespace(scope);
    /* [dcl.link]/1 [impl.clang]: a name of C language linkage keeps its
       external linkage there, its symbol the name */
    if (in_unnamed && implied == entity::Linkage::external && !c_language)
        implied = entity::Linkage::internal;
    /* [over.pre]/1: "When two or more different declarations are specified
       for a single name in the same scope, that name is said to be
       overloaded"; [over.load]/1: "Not all function declarations can be
       overloaded."  A function of the name with the same parameter-type-list
       is the one this declaration redeclares; with none, it declares another
       function of the set */
    entity_index overloads = 0;
    /* [basic.scope.declarative]/4, [temp.over]/1: a function declared after a
       function template of the name in the same scope: the name is held by
       the template (function_template_definition), the function one of the
       non-template functions a call of it weighs (template_name_functions);
       a declaration of one of them with the same parameters redeclares it */
    entity_index held_name = 0;
    if (prior && kind == entity::Kind::function && !qualified &&
        entity_table[prior].kind == entity::Kind::none &&
        entity_table[prior].held_by_template &&
        entity_table[prior].enclosing == scope && (!c_language || joined_set)) {
        /* (only while a usable template holds it) */
        bool usable = false;
        const record_chains &chains = held_templates();
        for (uint32_t i = chains.first(prior); i; i = chains.after(i))
            if (!function_templates[template_ref::from_number(i)].unusable)
                usable = true;
        if (!usable)
            return not_supported_because(
                declaration, "basic.scope.declarative",
                "a function beside an unusable function template of its name");
        held_name = prior;
        prior = 0;
        for (const template_name_function &x : template_name_functions)
            if (x.name == held_name &&
                same_parameters(type_table,
                                entity_table[x.function].type.unqualified(),
                                type.unqualified()))
                prior = x.function;
        if (!prior && !qualified) {
            /* [namespace.memdef]/3: a function a friend declaration
               declared first, its name not bound: it is now one of the
               non-template functions of the name */
            prior = declared_unbound(scope, name, type);
            if (prior) {
                template_name_function x;
                x.name = held_name;
                x.function = prior;
                template_name_functions.append(x);
            }
        }
    }
    if (prior && kind == entity::Kind::function &&
        entity_table[prior].kind == entity::Kind::function) {
        /* [ext:gnu_attributes] [impl.clang] a function with clang's
           enable_if is another than one of the same parameters without */
        entity_index same = 0;
        for (entity_index o = prior; o && !same;
             o = entity_table[o].details().next_overload)
            if (same_parameters(type_table, entity_table[o].type.unqualified(),
                                type.unqualified()) &&
                entity_table[o].gnu_flags.has(GnuFlag::enable_if) ==
                    s.gnu_flags.has(GnuFlag::enable_if))
                same = o;
        /* a function declared before by a friend declaration only
           ([namespace.memdef]/3), whose name is bound to others */
        if (!same && !qualified) {
            /* [namespace.memdef]/3, [class.friend]/6: the definition (or
               redeclaration) in the namespace is of the function the friend
               declaration declared there; it now joins the name's set */
            entity_index u = declared_unbound(scope, name, type);
            if (u) {
                if (entity_table[prior].named_by_using ||
                    entity_table[u].details().next_overload)
                    return not_supported_because(
                        declaration, "class.friend",
                        "a friend-declared function that cannot join the "
                        "overload set");
                entity_index last = prior;
                while (entity_table[last].details().next_overload)
                    last = entity_table[last].details().next_overload;
                entity_table.set(entity_table[last],
                                 &entity_details::next_overload, u);
                entity_table.set(entity_table[u], &entity_details::hidden_type,
                                 entity_table[prior].details().hidden_type);
                same = u;
            }
        }
        if (!same && qualified)
            /* [dcl.meaning]/1: "the declaration shall refer to a previously
               declared member of the class or namespace to which the
               qualifier refers" */
            return ill_formed_at_token(id,
                                       "a qualified declaration shall refer "
                                       "to a previously declared member of "
                                       "the namespace",
                                       "dcl.meaning");
        if (!same) {
            /* [dcl.link]/6: "At most one function with a particular name
               can have C language linkage."  /1: "All function types,
               function names with external linkage, and variable names with
               external linkage have a language linkage": a function with
               internal linkage has none */
            for (entity_index o : overloads_of(prior))
                if (c_language && !s.static_ && !in_unnamed &&
                    !s.gnu_flags.has(GnuFlag::overloadable) &&
                    entity_table[o].c_language_linkage &&
                    entity_table[o].linkage_of_name !=
                        entity::Linkage::internal)
                    return ill_formed_at_token(id,
                                               "at most one function with a "
                                               "particular name can have C "
                                               "language linkage",
                                               "dcl.link");
            overloads = prior;
        }
        prior = same;
    }
    if (prior) {
        entity &e = entity_table[prior];
        /* declared by a declaration not analysed (hold_names): the
           detail names the reason, which --why follows to that declaration */
        if (e.kind == entity::Kind::none) {
            analysis_result refused =
                not_supported(declaration, "basic.scope.declarative");
            if (e.details().held_by == entity_details::HeldCause::refused)
                name_unsupported_detail(id, "is declared by a declaration "
                                            "with no rules yet");
            else
                name_held_detail(id, e.details().held_by);
            last_unsupported_held_by(prior);
            return refused;
        }
        /* [basic.scope.declarative]/4: "Given a set of declarations in a
           single declarative region, each of which specifies the same
           unqualified name, they shall all refer to the same entity, or all
           refer to functions and function templates" */
        if (e.kind != kind)
            return ill_formed_at_token(id,
                                       "declarations of the same name in a "
                                       "declarative region shall all refer to "
                                       "the same entity, or all to functions",
                                       "basic.scope.declarative");
        if (kind == entity::Kind::typedef_name) {
            /* [dcl.typedef]/6: "In a given scope, a typedef specifier shall
               not be used to redeclare the name of any type declared in
               that scope to refer to a different type." */
            if (!(e.type == type)) {
                /* a specialization whose definition failed (one named
                   only is defined when used, [temp.inst]/2) is no known
                   type to compare */
                const struct type &was = type_table[e.type.unqualified()];
                const struct type &now = type_table[type.unqualified()];
                if ((was.kind == type::Kind::class_type &&
                     entity_table[was.entity].kind !=
                         entity::Kind::class_type) ||
                    (now.kind == type::Kind::class_type &&
                     entity_table[now.entity].kind != entity::Kind::class_type))
                    return not_supported_because(
                        declaration, "temp.inst",
                        "a typedef redeclared with an unanalysed class "
                        "specialization");
                /* decltype of a name no rules hold has a dependent type
                   of its own, which compares with nothing */
                if (was.kind == type::Kind::dependent ||
                    now.kind == type::Kind::dependent)
                    return not_supported_because(
                        declaration, "dcl.typedef",
                        "a typedef redeclared with a dependent type");
                return ill_formed_at_token(id,
                                           "a typedef specifier shall not be "
                                           "used to redeclare the name of a "
                                           "type to refer to a different type",
                                           "dcl.typedef");
            }
        } else if (kind == entity::Kind::function) {
            /* (a function of the same parameters: overloads above) */
            if (e.implicit && e.operator_function &&
                e.details().implemented ==
                    preprocessing_op_or_punc::EQUAL_EQUAL)
                return not_supported_because(
                    declaration, "class.compare.default",
                    "a redeclaration of the == a friend defaulted <=> "
                    "declares");
            if (!(e.type == type) && differ_in_exceptions(e.type, type)) {
                /* [except.spec]/4: "If any declaration of a function has an
                   exception specification that is not a noexcept-
                   specification allowing all exceptions, all declarations
                   ... shall have a compatible exception specification."
                   [impl.clang] a redeclaration without a
                   noexcept-specifier keeps the first one's
                   (-Wmissing-exception-spec), as one in a system header or
                   with Microsoft's extensions does */
                bool missing = type_table[e.type.unqualified()].non_throwing &&
                               !exceptions.written;
                if (missing) {
                    type = e.type;
                } else {
                    /* (a function declared nothrow: its implicit
                       specification is non-throwing, as noexcept's) */
                    /* (a defaulted comparison's is deduced, not yet known to
                       differ: [except.spec]/9) */
                    bool deduced =
                        e.exceptions.allows ==
                            exception_specification::Allowance::implicit &&
                        e.operator_function &&
                        (e.details().implemented ==
                             preprocessing_op_or_punc::SPACESHIP ||
                         e.details().implemented ==
                             preprocessing_op_or_punc::EQUAL_EQUAL);
                    if (!deduced &&
                        !same_exceptions(e.exceptions, exceptions)) {
                        VTRY(r, mismatched_exceptions(id));
                    }
                    /* the later declaration's, [impl.clang] as clang's */
                    e.type = type;
                }
            }
            /* [except.spec]/4: the specifications of two declarations are
               compatible when both allow every exception or both name the
               same set (a function with none, or a deallocation function,
               taking the other's: [impl.clang]).  The type compares them
               where it holds one (above) */
            VTRY(r, compatible_exceptions(id, prior, exceptions));
            /* [dcl.spec.auto]/13: a redeclaration of a function whose
               return type was deduced uses the declared placeholder
               (placeholder_declaration checked it): it declares the
               function of the deduced type */
            if (!(e.type == type) &&
                e.details().declared_returns.unqualified() &&
                function_returning(e.type, e.details().declared_returns) ==
                    type)
                type = e.type;
            /* [over.load]/2: "Function declarations that differ only in the
               return type, the exception specification, or both cannot be
               overloaded." */
            if (!(e.type == type))
                return ill_formed_at_token(id,
                                           "function declarations that differ "
                                           "only in the return type cannot be "
                                           "overloaded",
                                           "over.load");
        } else if (!(e.type == type) &&
                   !differ_in_major_bound(type_table, e.type, type)) {
            /* [basic.link]/11: "the types specified by all declarations
               referring to a given variable or function shall be
               identical" */
            return ill_formed_at_token(id,
                                       "the types specified by all "
                                       "declarations referring to a given "
                                       "variable shall be identical",
                                       "basic.link");
        }
        /* [basic.def.odr]/1: "No translation unit shall contain more than
           one definition of any variable, function" */
        if (definition && e.defined)
            return ill_formed_at_token(id,
                                       "no translation unit shall contain "
                                       "more than one definition of any "
                                       "variable or function",
                                       "basic.def.odr");
        if (kind == entity::Kind::function &&
            e.kind == entity::Kind::function) {
            VTRY(r, constexpr_redeclaration(id, prior, s.constexpr_));
        }
        /* [dcl.stc]/6: "The linkages implied by successive declarations for
           a given entity shall agree." */
        if (implied == entity::Linkage::internal && !in_unnamed &&
            e.linkage_of_name == entity::Linkage::external &&
            kind == entity::Kind::function &&
            s.gnu_flags.has(GnuFlag::overloadable)) {
            /* clang's __attribute__((overloadable)) (glibc _FORTIFY_SOURCE=2):
               a static inline fortify wrapper over an extern C declaration */
        } else if (implied == entity::Linkage::internal && !in_unnamed &&
                   e.linkage_of_name == entity::Linkage::external &&
                   tokens.files.behavior.microsoft_extensions) {
            /* Microsoft's extension: the name keeps its external linkage */
            VTRY(r, extension_used(diagnostic_id::sema_static_after_non_static,
                                   id));
        } else if (implied == entity::Linkage::internal && !in_unnamed &&
                   e.linkage_of_name == entity::Linkage::external)
            return ill_formed_at_token(id,
                                       "the linkages implied by successive "
                                       "declarations for a given entity "
                                       "shall agree",
                                       "dcl.stc");
        if (definition)
            e.defined = true;
        /* the bound a later declaration gives an array */
        if (type_table[type.unqualified()].kind == type::Kind::array &&
            type_table[type.unqualified()].bound_known)
            e.type = type;
        entity_table.add_declaration(prior, declaration);
        declared_entity = prior;
    } else {
        if (const_object)
            implied = entity::Linkage::internal;
        /* [basic.link]/4.3: an unnamed class without a typedef name for
           linkage purposes ([dcl.typedef]/9) has no name for linkage; a
           variable of its type is [basic.link]/8's "entity with no
           linkage" type's, which [impl.clang] clang gives internal linkage */
        bool unnamed_type = false;
        if (kind == entity::Kind::variable &&
            implied == entity::Linkage::external &&
            unnamed_class_object(type)) {
            implied = entity::Linkage::internal;
            unnamed_type = true;
        }
        /* [impl.clang] a function or variable whose type is made of a
           class or enumeration of an unnamed namespace cannot be named in
           another translation unit: its symbol is local */
        if ((kind == entity::Kind::variable ||
             kind == entity::Kind::function) &&
            implied == entity::Linkage::external && !c_language &&
            type_without_external_linkage(type)) {
            implied = entity::Linkage::internal;
            unnamed_type = true;
        }
        if (!overloads && !held_name)
            no_claims_after_hiding(name);
        /* [namespace.udecl]/11: a using-declaration names the
           declarations before it, so this overload is not one of the set it
           introduced.  The using-declaration's name is bound to that chain:
           the new function goes in front of it, and this scope's name to
           the new head */
        bool shared = false;
        for (entity_index o : overloads_of(overloads))
            if (entity_table[o].named_by_using)
                shared = true;
        entity_index e = entity_table.make(kind, name, scope);
        entity_table.set(entity_table[e], &entity_details::hidden_type, hides);
        entity_table[e].unnamed_type_linkage = unnamed_type;
        entity_table[e].type = type;
        entity_table[e].linkage_of_name = implied;
        entity_table[e].defined = definition;
        if (kind == entity::Kind::function)
            entity_table[e].exceptions = exceptions;
        entity_table.add_declaration(e, declaration);
        if (overloads && shared) {
            entity_table.set(entity_table[e], &entity_details::next_overload,
                             overloads);
            entity_table.set(entity_table[e], &entity_details::hidden_type,
                             entity_table[overloads].details().hidden_type);
            entity_table.bind(scope, name, e);
        } else if (overloads) {
            /* another function of the set: last in its chain, the name
               still bound to the first */
            entity_index last = overloads;
            while (entity_table[last].details().next_overload)
                last = entity_table[last].details().next_overload;
            entity_table.set(entity_table[last], &entity_details::next_overload,
                             e);
            entity_table.set(entity_table[e], &entity_details::hidden_type,
                             entity_table[overloads].details().hidden_type);
        } else if (held_name) {
            template_name_function x;
            x.name = held_name;
            x.function = e;
            template_name_functions.append(x);
        } else {
            entity_table.bind(scope, name, e);
        }
        declared_entity = e;
    }
    /* [basic.def.odr]/11: "A definition of an inline function or variable
       shall be reachable from the end of every definition domain in which
       it is odr-used outside of a discarded statement."  So it is emitted
       where it is used; an entity is inline once a declaration says so */
    if (s.inline_)
        entity_table[declared_entity].inline_ = true;
    /* [dcl.constexpr]/1: "A function or static data member declared with
       the constexpr or consteval specifier is implicitly an inline function
       or variable"; the rules on a definition's body are function_body's
       (function-definition.cpp) */
    if (s.constexpr_ &&
        entity_table[declared_entity].kind == entity::Kind::function) {
        entity_table[declared_entity].inline_ = true;
        entity_table[declared_entity].constexpr_ = true;
        entity_table[declared_entity].immediate = s.consteval_;
    }
    declared_name d;
    d.declaration = declaration;
    d.outermost = current_declaration;
    d.entity = declared_entity;
    d.id = id;
    d.kind = kind;
    d.type = type;
    /* a qualified name's claim would be looked up where the declaration
       is, not in its namespace */
    d.claimable = declarations_claimable && !qualified;
    declared_names.append(d);
    return analysis_result::well_formed;
}

/*
 * [except.spec]/4: "If any declaration of a function has an exception
 * specification that is not a noexcept-specification allowing all
 * exceptions, all declarations, including the definition and any explicit
 * specialization, of that function shall have a compatible exception
 * specification."  Two are compatible when both allow every exception or
 * both name the same set of types (same_exceptions); a declaration without
 * one has its implicit specification (resolved_exceptions: a destructor's
 * and a deallocation function's are non-throwing, [except.spec]/8, /12).
 * A declaration without one after a noexcept(true) one is checked by the
 * function's type (above).
 */
analysis_result
semantic_analysis::compatible_exceptions(token_index id, entity_index prior,
                                         exception_specification now)
{
    exception_specification before = entity_table[prior].exceptions;
    /* (an entity whose specification is not recorded: an implicitly
       declared one but a deallocation function) */
    if (before.allows == exception_specification::Allowance::implicit ||
        before.allows == exception_specification::Allowance::unknown ||
        now.allows == exception_specification::Allowance::unknown ||
        same_exceptions(before, now))
        return analysis_result::well_formed;
    /* [impl.clang] a declaration without one keeps the first's
       (-Wmissing-exception-spec: an error clang recovers from, as the
       type's check above does for noexcept) */
    if (!now.written)
        return analysis_result::well_formed;
    /* [impl.clang] before C++17 the specification is no part of the type:
       an error clang recovers from without making the declaration invalid,
       which redeclares the function */
    if (!tokens.files.behavior.has(
            language_feature::exception_specification_in_type)) {
        return analysis_result::well_formed;
    }
    return mismatched_exceptions(id);
}

/* [except.spec]/4 not met at id: an error, or [impl.clang] with Microsoft's
   extensions or in a system header clang's warning (-Wmicrosoft-exception-
   spec), the later declaration's specification taken */
analysis_result semantic_analysis::mismatched_exceptions(token_index id)
{
    if (in_system_header(id) || tokens.files.behavior.microsoft_extensions)
        return recoverable_extension_used(
            diagnostic_id::sema_mismatched_exception_specification, id);
    return ill_formed_at_token(id,
                               "all declarations of a function shall have a "
                               "compatible exception specification",
                               "except.spec");
}

/*
 * [namespace.udecl]/14: "If a function declaration in namespace scope or
 * block scope has the same name and parameter-type-list as a function
 * introduced by a using-declaration, and the declarations do not declare the
 * same function, the program is ill-formed."  (Not in a template's
 * instantiation: [impl.clang] clang does not diagnose those either.)
 */
__attribute__((noinline)) analysis_result
semantic_analysis::using_function_conflict(token_index id, entity_index prior,
                                           entity_index scope,
                                           entity::Kind kind,
                                           qualified_type type)
{
    if (kind != entity::Kind::function || instantiating ||
        class_instantiating || instantiation_depth ||
        entity_table[prior].kind != entity::Kind::function)
        return analysis_result::well_formed;
    owned_array<entity_index> introduced;
    overload_set(prior, introduced);
    for (entity_index f : introduced)
        if (entity_table[f].kind == entity::Kind::function &&
            entity_table[f].enclosing != scope &&
            same_parameters(type_table, entity_table[f].type.unqualified(),
                            type.unqualified()))
            return ill_formed_at_token(
                id,
                "a function declaration with the same name and "
                "parameter-type-list as a function introduced by a "
                "using-declaration, which does not declare the same "
                "function, is ill-formed",
                "namespace.udecl");
    return analysis_result::well_formed;
}

/* [dcl.constexpr]/1: every redeclaration must repeat constexpr. */
analysis_result semantic_analysis::constexpr_redeclaration(token_index id,
                                                           entity_index prior,
                                                           bool specified)
{
    if (entity_table[prior].constexpr_ != specified)
        return ill_formed_at_token(id,
                                   "all declarations of a constexpr function "
                                   "shall contain the constexpr specifier",
                                   "dcl.constexpr");
    return analysis_result::well_formed;
}

/*
 * [basic.link]/6: "The name of a function declared in block scope and the name
 * of a variable declared by a block scope extern declaration have linkage. ...
 * If there is a visible declaration of an entity with linkage, ignoring
 * entities declared outside the innermost enclosing namespace scope, such that
 * the block scope declaration would be a (possibly ill-formed) redeclaration if
 * the two declarations appeared in the same declarative region, the block scope
 * declaration declares that same entity and receives the linkage of the
 * previous declaration.  If there is more than one such matching entity, the
 * program is ill-formed. Otherwise, if no matching entity is found, the block
 * scope entity receives external linkage."  /7: "When a block scope declaration
 * of an entity with linkage is not found to refer to some other declaration,
 * then that entity is a member of the innermost enclosing namespace. However
 * such a declaration does not introduce the member name in its namespace
 * scope."
 *
 * The name is bound in the block to the namespace's entity; an entity
 * first declared so is kept (block_declared) for the declarations of it
 * that follow, in a block or in its namespace.
 */
analysis_result semantic_analysis::declare_in_block_with_linkage(
    SyntaxRef declaration, token_index id, entity::Kind kind,
    qualified_type type, const specified &s, bool initialized,
    entity_index &declared_entity)
{
    uint32_t name = tokens.identifier(id);
    entity_index block = current_scope;
    entity_index space = enclosing_namespace(block);
    /* [dcl.stc]/4: "There can be no static function declarations within a
       block" */
    if (kind == entity::Kind::function && s.static_)
        return ill_formed_at_token(id,
                                   "there can be no static function "
                                   "declarations within a block",
                                   "dcl.stc");
    /* [dcl.init]/5: "A declaration of a block-scope variable with external
       or internal linkage that has an initializer is ill-formed." */
    if (initialized)
        return ill_formed_at_token(id,
                                   "a declaration of a block-scope variable "
                                   "with external or internal linkage that "
                                   "has an initializer is ill-formed",
                                   "dcl.init");
    if ((s.constexpr_ && kind != entity::Kind::function) ||
        function_qualified())
        return not_supported_because(
            declaration, "basic.link",
            "a constexpr or cv-qualified block declaration with linkage");
    if (kind == entity::Kind::variable) {
        const struct type &record = type_table[type.unqualified()];
        if (record.kind == type::Kind::class_type &&
            entity_table[record.entity].kind != entity::Kind::class_type)
            return not_supported_because(
                declaration, "class.pre",
                "a block extern variable of an unanalysed class");
        if (record.kind == type::Kind::fundamental &&
            record.fundamental == fundamental_type::void_)
            return not_supported_because(
                declaration, "basic.types",
                "a block extern variable of type void");
    }
    /* whether the entity e is what this declaration would redeclare */
    auto matches = [&](entity_index e, analysis_result &r) {
        const entity &x = entity_table[e];
        r = analysis_result::well_formed;
        if (x.kind != kind) {
            /* [basic.scope.declarative]/4: "they shall all refer to the
               same entity, or all refer to functions and function
               templates" */
            r = ill_formed_at_token(id,
                                    "declarations of the same name in a "
                                    "declarative region shall all refer to "
                                    "the same entity, or all to functions",
                                    "basic.scope.declarative");
            return false;
        }
        if (kind == entity::Kind::function) {
            if (!same_parameters(type_table, x.type.unqualified(),
                                 type.unqualified())) {
                /* another function of the name: an overload */
                r = not_supported_because(
                    declaration, "over",
                    "a block-scope overload of a function with linkage");
                return false;
            }
            r = constexpr_redeclaration(id, e, s.constexpr_);
            if (r != analysis_result::well_formed)
                return false;
            /* [over.load]/2 */
            if (!(x.type == type)) {
                r = ill_formed_at_token(id,
                                        "function declarations that differ "
                                        "only in the return type cannot be "
                                        "overloaded",
                                        "over.load");
                return false;
            }
            return true;
        }
        /* [basic.link]/11: "the types specified by all declarations
           referring to a given variable or function shall be identical,
           except that declarations for an array object can specify array
           types that differ by the presence or absence of a major array
           bound" */
        if (!(x.type == type) &&
            !differ_in_major_bound(type_table, x.type, type)) {
            r = ill_formed_at_token(id,
                                    "the types specified by all "
                                    "declarations referring to a given "
                                    "variable shall be identical",
                                    "basic.link");
            return false;
        }
        /* [dcl.array]/8: "if there is a preceding declaration of the
           entity in the same scope in which the bound was specified, an
           omitted array bound is taken to be the same as in that earlier
           declaration": a bound this block's declaration gives or omits is
           the type the name has in this scope only, which an entity's one
           type does not say */
        if (!(x.type == type)) {
            r = not_supported_because(
                declaration, "dcl.array",
                "a block redeclaration that gives or omits an array bound");
            return false;
        }
        return true;
    };
    entity_index target = 0;
    entity_index here = entity_table.find(block, name);
    if (here) {
        const entity &x = entity_table[here];
        if (x.kind == entity::Kind::none ||
            entity_table.bound_by_using(block, name))
            return not_supported_because(declaration, "basic.scope.declarative",
                                         "a block declaration over an "
                                         "unanalysed or using-declared name");
        /* a local entity of the block: [basic.scope.declarative]/4 */
        if (!is_namespace(x.enclosing))
            return ill_formed_at_token(id,
                                       "declarations of the same name in a "
                                       "declarative region shall all refer "
                                       "to the same entity, or all to "
                                       "functions",
                                       "basic.scope.declarative");
    }
    bool overloading = false;
    lookup_result visible = lookup_unqualified(name, lookup_filter::any);
    if (visible.unknown || visible.ambiguous)
        return not_supported_because(
            declaration, "basic.link",
            "a block extern whose name lookup is unknown or ambiguous");
    if (visible.entity) {
        const entity &x = entity_table[visible.entity];
        bool has_linkage = (x.kind == entity::Kind::function ||
                            x.kind == entity::Kind::variable) &&
                           is_namespace(x.enclosing);
        if (has_linkage && x.enclosing == space) {
            /* found there, or through a block's declaration of it; not
               through a using-declaration or using-directive */
            if (entity_table.bound_by_using(visible.found_in, name) ||
                (is_namespace(visible.found_in) && visible.found_in != space))
                return not_supported_because(declaration, "basic.link",
                                             "a block extern found through a "
                                             "using declaration or directive");
            analysis_result r;
            /* [over.dcl]/1 ff.: a function of another signature is another
               function of the name, an overload, which hides the outer
               scope's functions: [basic.scope.block]/2 */
            entity_index same = visible.entity;
            if (kind == entity::Kind::function) {
                owned_array<entity_index> functions;
                overload_set(visible.entity, functions);
                same = {};
                for (entity_index f : functions)
                    if (entity_table[f].kind == entity::Kind::function &&
                        same_parameters(type_table,
                                        entity_table[f].type.unqualified(),
                                        type.unqualified()))
                        same = f;
            }
            /* [basic.link]/6: one of the namespace's functions of the name
               that the block's overloads hide is still what a declaration
               of its signature would redeclare */
            if (!same && kind == entity::Kind::function) {
                owned_array<entity_index> namespace_functions;
                if (entity_index member = entity_table.find(space, name))
                    overload_set(member, namespace_functions);
                for (entity_index f : block_declared)
                    if (entity_table[f].enclosing == space &&
                        entity_table[f].name == name)
                        namespace_functions.append(f);
                for (entity_index f : namespace_functions)
                    if (entity_table[f].kind == entity::Kind::function &&
                        entity_table[f].enclosing == space &&
                        same_parameters(type_table,
                                        entity_table[f].type.unqualified(),
                                        type.unqualified()))
                        same = f;
            }
            if (same) {
                if (!matches(same, r))
                    return r;
                target = same;
            } else {
                overloading = true;
            }
        } else if (!is_namespace(visible.found_in) ||
                   visible.found_in == space) {
            /* a local name that hides the namespace's, a using-declaration
               in a block, or a name of the namespace that is no function
               or variable: what the declaration then declares has no
               rules yet */
            return not_supported_because(
                declaration, "basic.link",
                "a block extern of a name hidden or of another kind");
        }
        /* else: an entity of an outer namespace, which is ignored */
    }
    if (!target && !overloading) {
        /* the name is not visible: one a block declared before, or (a
           name hidden by nothing) one of the namespace */
        for (entity_index e : block_declared)
            if (entity_table[e].enclosing == space &&
                entity_table[e].name == name)
                target = e;
        entity_index member = entity_table.find(space, name);
        if (!target && member)
            /* hidden by an outer namespace's name found first? not so:
               lookup would have found it */
            return not_supported_because(declaration, "basic.link",
                                         "a block extern of a namespace member "
                                         "that lookup did not find");
        if (target) {
            analysis_result r;
            if (!matches(target, r))
                return r;
        }
    }
    if (!target) {
        target = entity_table.make(kind, name, space);
        entity &made = entity_table[target];
        made.type = type;
        if (kind == entity::Kind::function && s.constexpr_) {
            made.constexpr_ = true;
            made.inline_ = true;
        }
        made.linkage_of_name = entity::Linkage::external;
        /* [basic.link]/4: within an unnamed namespace, internal */
        if (within_unnamed_namespace(space))
            made.linkage_of_name = entity::Linkage::internal;
        /* [dcl.link]/5 */
        if (c_language && !(kind == entity::Kind::function &&
                            s.gnu_flags.has(GnuFlag::overloadable)))
            entity_table.give_c_linkage(target);
        block_declared.append(target);
    }
    if (s.inline_)
        return ill_formed_at_token(id,
                                   "the inline specifier shall not appear on "
                                   "a block scope declaration",
                                   "dcl.inline");
    entity_table.add_declaration(target, declaration);
    if (kind == entity::Kind::function) {
        UsingHiddenType b;
        b.scope = block;
        b.name = name;
        block_function_scopes.append(b);
    }
    if (here && overloading) {
        /* another function of the name this block declared: it follows
           them in the block's overload set */
        entity_index last = here;
        while (entity_table[last].details().next_overload)
            last = entity_table[last].details().next_overload;
        if (last != target)
            entity_table.set(entity_table[last], &entity_details::next_overload,
                             target);
    } else {
        entity_table.bind(block, name, target);
    }
    declared_entity = target;
    declared_name d;
    d.declaration = declaration;
    d.outermost = current_declaration;
    d.entity = target;
    d.id = id;
    d.kind = kind;
    d.type = type;
    d.claimable = declarations_claimable;
    declared_names.append(d);
    return analysis_result::well_formed;
}

void semantic_analysis::no_claims_after_hiding(uint32_t name)
{
    lookup_result outer = lookup_unqualified(name, lookup_filter::any);
    if (!outer.entity && !outer.unknown && !outer.ambiguous)
        return;
    /* the expressions of the declaration (in a block: of the statement)
       analysed so far */
    for (size_t i = expressions.size(); i-- > 0;) {
        analysed_expression &x = expressions[i];
        if (x.declaration != current_declaration || x.place != claim_place)
            break;
        x.placeable = false;
    }
}

/*
 * [basic.scope.block]/1: "A name declared in a block is local to that
 * block; it has block scope."  A local variable or typedef-name, its
 * object's rules checked by declare.
 */
analysis_result semantic_analysis::declare_local(
    SyntaxRef declaration, token_index id, entity::Kind kind,
    qualified_type type, const specified &s, entity_index &declared_entity)
{
    uint32_t name = tokens.identifier(id);
    entity_index scope = current_scope;
    entity_index prior = entity_table.find(scope, name);
    /* the class or enumeration of the block the name hides (declare) */
    entity_index hides = declaration_hides;
    if (hides)
        prior = 0;
    if (prior) {
        const entity &e = entity_table[prior];
        if (e.kind == entity::Kind::none)
            return not_supported_because(declaration, "basic.scope.declarative",
                                         "a local redeclaration of a name from "
                                         "an unanalysed declaration");
        /* C++26's name-independent declarations (P2169, not in C++20): a
           variable named _ may be declared again */
        owned_buffer spelling;
        tokens.spelling(id, spelling.get());
        if (spelling.size() == 1 && spelling.data()[0] == '_')
            return not_supported_because(
                declaration, "basic.scope.declarative",
                "a second declaration of the name _ in a block");
        /* [dcl.typedef]/6: "In a given non-class scope, a typedef
           specifier can be used to redeclare the name of any type declared
           in that scope to refer to the type to which it already refers." */
        if (e.kind == entity::Kind::typedef_name &&
            kind == entity::Kind::typedef_name) {
            if (!(e.type == type) &&
                (type_table[e.type.unqualified()].kind ==
                     type::Kind::dependent ||
                 type_table[type.unqualified()].kind == type::Kind::dependent))
                return not_supported_because(
                    declaration, "dcl.typedef",
                    "a local typedef redeclared with a dependent type");
            if (!(e.type == type))
                return ill_formed_at_token(id,
                                           "a typedef specifier shall not be "
                                           "used to redeclare the name of a "
                                           "type to refer to a different type",
                                           "dcl.typedef");
            entity_table.add_declaration(prior, declaration);
            declared_entity = prior;
            return analysis_result::well_formed;
        }
        if (e.kind != kind)
            return ill_formed_at_token(id,
                                       "declarations of the same name in a "
                                       "declarative region shall all refer to "
                                       "the same entity, or all to functions",
                                       "basic.scope.declarative");
        /* [basic.def.odr]/1: "No translation unit shall contain more than
           one definition of any variable" */
        return ill_formed_at_token(id,
                                   "no translation unit shall contain more "
                                   "than one definition of any variable",
                                   "basic.def.odr");
    }
    entity_index conflicts = entity_table[scope].conflicts;
    if (conflicts) {
        entity_index other = entity_table.find(conflicts, name);
        /* [basic.scope.block]/2: "If a declaration that is not a name-independent declaration and that binds a
           name in the block scope S of a ... handler of a function-try-block potentially conflicts with a
           declaration whose target scope is the parent scope of S, the program is ill-formed": the
           outermost block of a handler whose scope conflicts with the parameters' */
        entity_index outer = entity_table[conflicts].conflicts;
        if (!other && outer && entity_table[outer].parameter_scope &&
            !entity_table[conflicts].parameter_scope) {
            other = entity_table.find(outer, name);
            if (other)
                conflicts = outer;
        }
        if (other && entity_table[other].kind == entity::Kind::none)
            return not_supported_because(
                declaration, "basic.scope.block",
                "a local name conflicting with an unanalysed declaration");
        if (other && entity_table[conflicts].parameter_scope)
            /* [basic.scope.param]/1: "A parameter name shall not be
               redeclared in the outermost block of the function
               definition" */
            return ill_formed_at_token(id,
                                       "a parameter name shall not be "
                                       "redeclared in the outermost block of "
                                       "the function definition",
                                       "basic.scope.param");
        if (other)
            /* [basic.scope.block]/3: "Names declared in the init-statement,
               ... and in the condition of if, while, for, and switch
               statements are local to the if, while, for, or switch
               statement (including the controlled statement), and shall not
               be redeclared in a subsequent condition of that statement nor
               in the outermost block (or, for the if statement, any of the
               outermost blocks) of the controlled statement." */
            return ill_formed_at_token(id,
                                       "a name declared in the init-statement "
                                       "or condition of a statement shall not "
                                       "be redeclared in the outermost block "
                                       "of the controlled statement",
                                       "basic.scope.block");
    }
    no_claims_after_hiding(name);
    entity_index e = entity_table.make(kind, name, scope);
    entity_table.set(entity_table[e], &entity_details::hidden_type, hides);
    entity_table[e].type = type;
    entity_table[e].argument_bound =
        argument_named && argument_bound_type(type);
    entity_table[e].linkage_of_name = entity::Linkage::none;
    entity_table[e].defined = kind == entity::Kind::variable;
    /* [basic.stc.auto]/1: "Variables that belong to a block or parameter
       scope and are not explicitly declared static, thread_local, or
       extern have automatic storage duration." */
    entity_table[e].automatic =
        kind == entity::Kind::variable && !s.static_ && !s.c11_thread_local;
    entity_table.add_declaration(e, declaration);
    entity_table.bind(scope, name, e);
    declared_entity = e;
    declared_name d;
    d.declaration = declaration;
    d.outermost = current_declaration;
    d.entity = declared_entity;
    d.id = id;
    d.kind = kind;
    d.type = type;
    d.claimable = declarations_claimable;
    declared_names.append(d);
    return analysis_result::well_formed;
}

entity_index semantic_analysis::open_scope(entity_index conflicts,
                                           bool parameters)
{
    entity_index s =
        entity_table.make(entity::Kind::block_scope, 0, current_scope);
    entity_table[s].conflicts = conflicts;
    entity_table[s].parameter_scope = parameters;
    current_scope = s;
    return s;
}

} // namespace cplusplus
