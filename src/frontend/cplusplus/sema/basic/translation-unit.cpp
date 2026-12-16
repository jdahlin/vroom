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
#include "common/attributes.h"
#include "../../cplusplus-internal.h"
#include "frontend/cplusplus/sema.h"

namespace cplusplus
{

/* [basic.type.qualifier]/3: "An array type whose elements are
   cv-qualified is also considered to have the same cv-qualifications as its
   elements." */
Qualifiers cv_of(const Types &table, QualifiedType t)
{
    const Type &record = table[t.unqualified()];
    if (record.kind == Type::Kind::Array)
        return cv_of(table, record.operand);
    return t.cv();
}
namespace
{

/* [basic.link]/11: "declarations for an array object can specify array
   types that differ by the presence or absence of a major array bound" */
bool differ_in_major_bound(const Types &table, QualifiedType a, QualifiedType b)
{
    const Type &x = table[a.unqualified()];
    const Type &y = table[b.unqualified()];
    return x.kind == Type::Kind::Array && y.kind == Type::Kind::Array &&
           x.operand == y.operand && x.bound_known != y.bound_known;
}
} // namespace

/* [over.load]/3, [dcl.fct]/4: whether two function types have the same
   parameter-type-list */
bool same_parameters(const Types &table, TypeIndex a, TypeIndex b)
{
    const Type &x = table[a];
    const Type &y = table[b];
    if (x.variadic != y.variadic || x.parameter_count != y.parameter_count)
        return false;
    for (uint32_t i = 0; i < x.parameter_count; i++)
        if (!(table.parameters(a)[i] == table.parameters(b)[i]))
            return false;
    return true;
}

/* [basic.link]/4.3: an unnamed class without a typedef name for linkage
   purposes ([dcl.typedef]/9), or an array of one */
bool SemanticAnalysis::unnamed_class_object(QualifiedType t) const
{
    EntityIndex k = element_class(t);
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
bool SemanticAnalysis::specialization_visible(EntityIndex e) const
{
    const Entity &x = entity_table[e];
    return (x.kind == Entity::Kind::Function ||
            x.kind == Entity::Kind::Variable) &&
           x.instantiation && x.linkage_of_name == Entity::Linkage::Internal &&
           !instantiations.at_index(x.instantiation.index())
                .explicit_specialization &&
           entity_table[specialized_template(e)].linkage_of_name ==
               Entity::Linkage::External &&
           !unit_local(e) && !type_without_external_linkage(x.type, true, true);
}

/* [basic.link]/4: whether a template argument names an entity that no
   other translation unit can name: a type without external linkage, the
   address of a function or object of internal linkage, such a template, or
   a pack with one of these */
SemanticAnalysis::UnitLocalQuery::UnitLocalQuery(const SemanticAnalysis &a)
    : analysis(a)
{
    analysis.unit_local_depth++;
}

SemanticAnalysis::UnitLocalQuery::~UnitLocalQuery()
{
    if (--analysis.unit_local_depth)
        return;
    for (EntityIndex e : analysis.unit_local_touched)
        analysis.unit_local_memo[e.index()] = 0;
    analysis.unit_local_touched.clear();
}

bool SemanticAnalysis::argument_unit_local(const TemplateArgument &a) const
{
    UnitLocalQuery query(*this);
    switch (a.kind) {
    case TemplateArgument::KindT::Type:
        return type_without_external_linkage(a.type, true, true);
    case TemplateArgument::KindT::Value:
        if (a.template_entity || !a.value)
            return false;
        if (type_table[a.type.unqualified()].kind !=
                Type::Kind::PointerToMember &&
            type_table[a.type.unqualified()].kind != Type::Kind::ClassType &&
            !address_parameter_type(a.type))
            return false;
        {
            EntityIndex named = entity_index_in(a.value);
            /* [impl.clang] (a local static of a function no other
               translation unit defines, neither inline nor a
               specialization: clang keeps the specialization to this
               unit) */
            if (entity_table[named].kind == Entity::Kind::Variable &&
                !entity_table[named].automatic) {
                EntityIndex owner = enclosing_function(entity_table, named);
                if (owner && !entity_table[owner].instantiation &&
                    (!entity_table[owner].inline_ ||
                     entity_table[owner].linkage_of_name ==
                         Entity::Linkage::Internal))
                    return true;
            }
            return entity_table[named].linkage_of_name ==
                       Entity::Linkage::Internal ||
                   unit_local(named);
        }
    case TemplateArgument::KindT::TemplateName: {
        if (a.template_entity)
            return false;
        EntityIndex named = entity_index_in(a.value);
        return entity_table[named].linkage_of_name ==
                   Entity::Linkage::Internal ||
               unit_local(named);
    }
    case TemplateArgument::KindT::Pack:
        /* (a pack's elements are not packs; one still standing for a
           template parameter pack has no elements here) */
        if (a.template_entity)
            return false;
        for (const TemplateArgument &element :
             pack_arguments.run(a.value, a.count)) {
            if (element.kind != TemplateArgument::KindT::Pack &&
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
bool SemanticAnalysis::unit_local(EntityIndex e) const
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
SemanticAnalysis::default_argument_closure_context(EntityIndex function) const
{
    if (!function || !entity_table[function].instantiation)
        return 0;
    EntityIndex pattern = specialized_template(function);
    if (!pattern)
        return 0;
    EntityIndex owner = entity_table[pattern].enclosing;
    if (!owner || entity_table[owner].kind != Entity::Kind::ClassType ||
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
    while (definition.is(SyntaxKind::TemplateDeclaration) &&
           definition.back().is_node())
        definition = definition.back();
    for (SyntaxElement part : definition.elements())
        if (part.is(SyntaxKind::DeclSpecifierSeq))
            for (SyntaxElement specifier : part.elements())
                if (specifier.keyword() == StandardKeyword::Inline)
                    return 1;
    return 2;
}

bool SemanticAnalysis::unit_local_uncached(EntityIndex e) const
{
    for (EntityIndex k = e; k; k = entity_table[k].enclosing) {
        const Entity &x = entity_table[k];
        if (x.kind == Entity::Kind::ClassType &&
            !x.details().closure_variable) {
            bool namespace_scope =
                !x.enclosing ||
                entity_table[x.enclosing].kind == Entity::Kind::NamespaceEntity;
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
        if (x.kind == Entity::Kind::Function && k != e) {
            EntityIndex declared = k;
            if (x.instantiation)
                declared = specialized_template(k);
            if (entity_table[declared].linkage_of_name ==
                Entity::Linkage::Internal)
                return true;
        }
        if (!x.instantiation)
            continue;
        const InstantiationRecord &made = instantiations[x.instantiation];
        for (const auto &argument :
             template_arguments.run(made.first_argument, made.argument_count))
            if (argument_unit_local(argument))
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
bool SemanticAnalysis::type_without_external_linkage(QualifiedType t,
                                                     bool visible,
                                                     bool arguments) const
{
    UnitLocalQuery query(*this);
    const struct Type &record = type_table[t.unqualified()];
    switch (record.kind) {
    case Type::Kind::ClassType:
    case Type::Kind::Enumeration: {
        const Entity &x = entity_table[record.entity];
        if (x.kind != Entity::Kind::ClassType &&
            x.kind != Entity::Kind::Enumeration)
            return false;
        if (visible && x.linkage_of_name == Entity::Linkage::None &&
            visible_local_class(entity_table, record.entity) &&
            !unit_local(record.entity))
            return false;
        /* (also a member class of a unit's own specialization, and a
           closure type of namespace scope) */
        if (arguments && unit_local(record.entity))
            return true;
        if (x.linkage_of_name != Entity::Linkage::External)
            return true;
        /* [basic.link]/4: an unnamed enumeration of namespace scope with
           no typedef name for linkage purposes has no name another
           translation unit could write (for a template argument) */
        if (arguments && !x.name && !x.details().linkage_name &&
            !x.details().lambda &&
            (!x.enclosing ||
             entity_table[x.enclosing].kind == Entity::Kind::NamespaceEntity))
            return true;
        /* [basic.link]/4 (clang's template argument list linkage): a class
           template specialization has the weakest linkage of its template
           arguments (overloaded<closure type of main>): unit_local above
           asked them already */
        return false;
    }
    case Type::Kind::Pointer:
    case Type::Kind::Array:
    case Type::Kind::LvalueReference:
    case Type::Kind::RvalueReference:
    case Type::Kind::BlockPointer:
        return type_without_external_linkage(record.operand, visible,
                                             arguments);
    case Type::Kind::Function: {
        CheckedSpan<const QualifiedType> parameters =
            type_table.parameters(t.unqualified());
        for (uint32_t i = 0; i < record.parameter_count; i++)
            if (!parameter_repeats(parameters, i) &&
                type_without_external_linkage(parameters[i], visible,
                                              arguments))
                return true;
        return type_without_external_linkage(record.operand, visible,
                                             arguments);
    }
    case Type::Kind::PointerToMember:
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
bool SemanticAnalysis::const_default_constructible(EntityIndex c) const
{
    const Entity &x = entity_table[c];
    for (EntityIndex k : constructors_of(x))
        if (!entity_table[k].implicit &&
            type_table[entity_table[k].type.unqualified()].parameter_count ==
                entity_table[k].details().default_arguments)
            return true;
    /* a constructor template callable without arguments, its parameters
       a pack or defaulted, is user-provided too */
    const RecordChains &held = held_templates();
    for (uint32_t t = held.first(x.details().constructor_templates);
         x.details().constructor_templates && t; t = held.after(t)) {
        const FunctionTemplate &f =
            function_templates[TemplateRef::from_number(t)];
        QualifiedType of = entity_table[f.entity].type;
        uint32_t required = type_table[of.unqualified()].parameter_count;
        if (required &&
            type_table[type_table.parameters(of.unqualified())[required - 1]
                           .unqualified()]
                    .kind == Type::Kind::PackExpansion)
            required--;
        if (required <= f.default_arguments)
            return true;
    }
    if (x.union_ && x.member_count)
        return false;
    for (EntityIndex member_index : members_of(x)) {
        const Entity &m = entity_table[member_index];
        /* an unnamed bit-field is not a member ([class.bit]/2) */
        if (m.bit_field && !m.name)
            continue;
        /* (7.4): "each direct non-variant non-static data member
           M of T has a default member initializer or ..." */
        if (m.details().default_initializer && !x.union_)
            continue;
        EntityIndex member = member_index;
        const struct Type &own = type_table[m.type.unqualified()];
        if (!x.union_ && own.kind == Type::Kind::ClassType &&
            entity_table[own.entity].details().anonymous_object == member &&
            entity_table[own.entity].union_) {
            /* (7.6): an anonymous union member has an initialized member */
            if (variant_initialized(member))
                continue;
            return false;
        }
        QualifiedType t = m.type;
        while (type_table[t.unqualified()].kind == Type::Kind::Array)
            t = type_table[t.unqualified()].operand;
        if (type_table[t.unqualified()].kind != Type::Kind::ClassType ||
            !const_default_constructible(type_table[t.unqualified()].entity))
            return false;
    }
    for (EntityIndex base : bases_of(x)) {
        const Entity &b = entity_table[base];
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
AnalysisResult SemanticAnalysis::declare(SyntaxRef declaration, TokenIndex id,
                                         Entity::Kind kind, QualifiedType type,
                                         const Specified &s,
                                         ExceptionSpecification exceptions,
                                         bool definition, bool initialized,
                                         EntityIndex &declared_entity)
{
    declared_entity = 0;
    if (kind != Entity::Kind::TypedefName) {
        VTRY(r, misplaced_function_qualifiers(declaration, type, false));
    }
    if (variable_instantiating && kind == Entity::Kind::Variable)
        return declare_variable_specialization(declaration, type, s,
                                               initialized, declared_entity);
    if (instantiating && kind == Entity::Kind::Function)
        return declare_specialization(declaration, id, type, s, exceptions,
                                      declared_entity);
    if (kind == Entity::Kind::Function)
        exceptions = resolved_exceptions(exceptions, type, s.gnu_flags);
    /* [ext.clang] function multiversioning: the plain form alone
       (plain_function_version) */
    if (OwnedBuffer version;
        kind == Entity::Kind::Function &&
        function_version(declaration, version) &&
        !plain_function_version(declaration, id, version, s, definition))
        return not_supported_because(
            declaration, "ext.clang",
            "a target_version declaration of a form without rules");
    uint32_t name = tokens.identifier(id);
    EntityIndex scope = current_scope;
    EntityIndex prior = 0;
    bool qualified = qualified_declarator;
    if (qualified) {
        /* a typedef-name is no member a qualified declarator-id declares
           again ([dcl.meaning]/1 has a function or variable in mind):
           clang's error [impl.clang], by a rule C++20 does not word */
        if (kind == Entity::Kind::TypedefName)
            return ill_formed_at_token(id,
                                       "a typedef declarator cannot be "
                                       "qualified",
                                       "dcl.meaning");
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
        /* [impl.clang] in its own namespace: clang's extra qualification
           warning, the declaration taken as qualified */
        if (current_scope == scope) {
            VTRY(r, extra_qualification(id));
        }
        /* [dcl.meaning]/1: "the declaration shall refer to a previously
           declared member of the class or namespace to which the qualifier
           refers (or, in the case of a namespace, of an element of the
           inline namespace set of that namespace) ... the member shall not
           merely have been introduced by a using-declaration in the scope
           of the class or namespace nominated by the nested-name-specifier
           of the declarator-id" */
        /* a function of a name a function template holds too (declared
           above, template_name_functions): the one with these parameters */
        EntityIndex beside_template = 0;
        EntityIndex holder = entity_table.find(scope, name);
        if (kind == Entity::Kind::Function && holder &&
            entity_table[holder].kind == Entity::Kind::None &&
            entity_table[holder].held_by_template)
            for (const TemplateNameFunction &x : template_name_functions)
                if (x.name == holder &&
                    entity_table[x.function].enclosing == scope &&
                    same_parameters(type_table,
                                    entity_table[x.function].type.unqualified(),
                                    type.unqualified()))
                    beside_template = x.function;
        LookupResult found;
        if (!beside_template)
            found = lookup_in_namespace(scope, name, LookupFilter::Any);
        if (beside_template) {
            prior = beside_template;
        } else if (found.ambiguous || found.unknown || !found.entity) {
            /* [dcl.meaning]/1: no member of the name at all (none a friend
               or block-scope declaration declared either, which lookup
               does not find, [namespace.memdef]/3) is no previously
               declared member */
            bool unbound = false;
            EntityIndex friend_declared = {};
            EntityIndex block_function = {};
            for (EntityIndex e : block_declared)
                if (entity_table[e].enclosing == scope &&
                    entity_table[e].name == name) {
                    unbound = true;
                    if (kind == Entity::Kind::Function &&
                        entity_table[e].kind == Entity::Kind::Function &&
                        same_parameters(type_table,
                                        entity_table[e].type.unqualified(),
                                        type.unqualified())) {
                        block_function = e;
                        for (const FriendRecord &f : friends)
                            if (f.befriended == e)
                                friend_declared = e;
                    }
                }
            /* [impl.clang] a function declared only at block scope (CWG
               165: not nominable, [dcl.meaning]/1) is the one the
               qualified definition declares again, as clang has it */
            if (!friend_declared && block_function &&
                entity_table[block_function].c_language_linkage == c_language)
                friend_declared = block_function;
            /* [namespace.memdef]/3 and [dcl.meaning]/1 (CWG 1477): a
               function a friend declaration made a member of the namespace
               is nominable there: this declaration is of it, and binds its
               name */
            if (friend_declared && !found.ambiguous && !found.unknown) {
                prior = friend_declared;
                entity_table.bind(scope, name, prior);
            } else {
                if (!found.ambiguous && !found.unknown && !unbound)
                    return ill_formed_at_token(
                        id,
                        "a qualified declarator-id shall refer to a "
                        "previously declared member of the namespace to "
                        "which the qualifier refers",
                        "dcl.meaning");
                /* one not found may be a friend's, declared in a class
                   ([namespace.memdef]/3) */
                return not_supported_because(
                    declaration, "dcl.meaning",
                    "a qualified declaration of a name not found "
                    "unambiguously");
            }
        } else {
            prior = found.entity;
            EntityIndex in = entity_table[prior].enclosing;
            if (entity_table.find(found.found_in, name) != prior ||
                found.found_in != in)
                /* named by a using-declaration there, or found through a
               using-directive */
                return not_supported_because(
                    declaration, "dcl.meaning",
                    "a qualified redeclaration through a "
                    "using declaration or directive");
            for (EntityIndex y = in; y != scope; y = entity_table[y].enclosing)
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
            (kind == Entity::Kind::Function || kind == Entity::Kind::Variable))
            for (EntityIndex e : block_declared)
                if (entity_table[e].enclosing == scope &&
                    entity_table[e].name == name &&
                    (kind != Entity::Kind::Function ||
                     entity_table[e].kind != Entity::Kind::Function ||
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
            (kind == Entity::Kind::Function || kind == Entity::Kind::Variable))
            if (EntityIndex g = entity_table.find(0, name))
                if (entity_table[g].kind == Entity::Kind::Variable &&
                    !(kind == Entity::Kind::Variable &&
                      entity_table[g].c_language_linkage))
                    return ill_formed_at_token(
                        id,
                        "an entity with C language linkage shall not be "
                        "declared with the same name as a variable in "
                        "global scope",
                        "dcl.link");
        if (!prior && c_language && is_namespace(scope) &&
            (kind == Entity::Kind::Function || kind == Entity::Kind::Variable))
            if (EntityIndex e = entity_table.find_c_linkage(name, kind)) {
                const Entity &x = entity_table[e];
                /* [impl.clang] the library function a builtin declares
                   implicitly is noexcept, and a declaration of the
                   library's name without noexcept is of it */
                bool library = x.gnu_flags.has(GnuFlag::LibraryFunction);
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
    if (prior && kind == Entity::Kind::TypedefName &&
        (entity_table[prior].kind == Entity::Kind::ClassType ||
         entity_table[prior].kind == Entity::Kind::Enumeration) &&
        type == entity_table[prior].type) {
        declared_entity = prior;
        return AnalysisResult::WellFormed;
    }
    /* [impl.clang] [dcl.typedef]/3 for a typedef-name a using-declaration
       brought into the scope: the same type is a redeclaration (the UCRT's
       using ::std::nullptr_t, then libc++'s typedef decltype(nullptr)
       nullptr_t) */
    if (prior && kind == Entity::Kind::TypedefName &&
        entity_table[prior].kind == Entity::Kind::TypedefName &&
        entity_table[prior].enclosing != scope &&
        type == entity_table[prior].type) {
        declared_entity = prior;
        return AnalysisResult::WellFormed;
    }
    /* a name a using-declaration brought into the scope ([namespace.udecl]/12:
       "Since a using-declaration is a declaration, the restrictions on
       declarations of the same name in the same declarative region also apply
       to using-declarations"): a function beside functions is an overload, the
       rest conflicts or hides */
    bool joined_set = false;
    /* a using-declaration's functions the declared function precedes */
    EntityIndex using_tail{};
    bool joined_using_set =
        prior && !qualified && entity_table.bound_by_using(scope, name);
    if (joined_using_set) {
        if (c_language && is_namespace(scope) &&
            kind == Entity::Kind::Function &&
            entity_table[prior].kind == Entity::Kind::None &&
            entity_table[prior].held_by_template &&
            function_template_of(prior)) {
            if (EntityIndex e = entity_table.find_c_linkage(name, kind)) {
                const Entity &x = entity_table[e];
                bool library = x.gnu_flags.has(GnuFlag::LibraryFunction);
                if (x.type == type ||
                    (library && differ_in_exceptions(x.type, type))) {
                    bool present = false;
                    for (const TemplateNameFunction &f :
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
                    return AnalysisResult::WellFormed;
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
        /* (and beside a variable it introduced, or a variable beside its
           function: extern int a; after using N::a;) */
        Entity::Kind prior_kind = entity_table[prior].kind;
        bool conflicting = ((prior_kind == Entity::Kind::Enumerator ||
                             prior_kind == Entity::Kind::Variable) &&
                            (kind == Entity::Kind::Variable ||
                             kind == Entity::Kind::Function)) ||
                           (prior_kind == Entity::Kind::Function &&
                            kind == Entity::Kind::Variable);
        if (conflicting && (prior_kind == Entity::Kind::Enumerator ||
                            entity_table[prior].enclosing != scope))
            return ill_formed_at_token(id,
                                       "a declaration conflicts with the "
                                       "target of a using-declaration in its "
                                       "scope",
                                       "basic.scope.declarative");
        if (AnalysisResult conflict =
                using_function_conflict(id, prior, scope, kind, type);
            conflict != AnalysisResult::WellFormed)
            return conflict;
        bool join = kind == Entity::Kind::Function && is_namespace(scope) &&
                    entity_table[prior].kind == Entity::Kind::None &&
                    entity_table[prior].held_by_template &&
                    function_template_of(prior);
        if (join) {
            const RecordChains &chains = held_templates();
            for (uint32_t i = chains.first(prior); i; i = chains.after(i))
                if (function_templates[TemplateRef::from_number(i)].name ==
                        prior &&
                    function_templates[TemplateRef::from_number(i)].unusable)
                    join = false;
        }
        if (join)
            for (const TemplateNameFunction &x : template_name_functions)
                /* (a function of this scope itself, declared before the
                   using-declaration, is redeclared, not conflicted with) */
                if (x.name == prior &&
                    entity_table[x.function].enclosing != scope &&
                    same_parameters(type_table,
                                    entity_table[x.function].type.unqualified(),
                                    type.unqualified()))
                    join = false;
        /* [namespace.udecl]/1, [over.load]/1: a function of other parameters
           beside the functions a using-declaration introduced into the
           namespace is another overload of the name here: the first of
           the scope's chain, the introduced ones after it (as
           void f(int); using M::f; makes it) */
        /* (a block's function declaration redeclaring the function its
           using-declaration introduced: declare_in_block_with_linkage) */
        if (!join && kind == Entity::Kind::Function && !is_namespace(scope) &&
            entity_table[scope].kind != Entity::Kind::ClassType && !qualified &&
            entity_table[prior].kind == Entity::Kind::Function &&
            is_namespace(entity_table[prior].enclosing) &&
            same_parameters(type_table, entity_table[prior].type.unqualified(),
                            type.unqualified()))
            prior = {};
        else if (!join && kind == Entity::Kind::Function &&
                 is_namespace(scope) && !c_language && !qualified &&
                 entity_table[prior].kind == Entity::Kind::Function &&
                 entity_table[prior].enclosing != scope) {
            using_tail = prior;
            prior = {};
        } else if (!join) {
            return not_supported_because(
                declaration, "namespace.udecl",
                "a declaration conflicting with a name introduced elsewhere");
        }
    }
    if (prior && joined_using_set) {
        if (entity_table[prior].enclosing != scope) {
            EntityIndex held =
                entity_table.make(Entity::Kind::None, name, scope);
            entity_table[held].held_by_template = true;
            for (size_t i = 0, k = function_templates.size(); i < k; i++)
                if (function_templates.at_index(i).name == prior) {
                    FunctionTemplate copy = function_templates.at_index(i);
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
    EntityIndex hides = 0;
    if (prior && (entity_table[prior].kind == Entity::Kind::ClassType ||
                  entity_table[prior].kind == Entity::Kind::Enumeration)) {
        /* [dcl.typedef]/6: a typedef-name declared again "to refer to the
           type to which it already refers" only; a class or enumeration
           of that name in the scope, and a typedef of a fundamental type,
           conflict ([basic.scope.declarative]/4) */
        if (kind == Entity::Kind::TypedefName && !qualified &&
            entity_table[prior].enclosing == scope &&
            type_table[type.unqualified()].kind == Type::Kind::Fundamental)
            return ill_formed_at_token(
                id,
                "a typedef-name can be redeclared only to refer to the type "
                "to which it already refers",
                "dcl.typedef");
        if (kind == Entity::Kind::TypedefName || qualified ||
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
        if (kind == Entity::Kind::Function ||
            (s.extern_ && kind == Entity::Kind::Variable)) {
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
    if (prior && kind == Entity::Kind::Variable &&
        entity_table[prior].kind == kind &&
        type_table[type.unqualified()].kind == Type::Kind::Array &&
        !type_table[type.unqualified()].bound_known &&
        differ_in_major_bound(type_table, entity_table[prior].type, type))
        type = entity_table[prior].type;
    const struct Type record = type_table[type.unqualified()];
    bool is_reference = record.kind == Type::Kind::LvalueReference ||
                        record.kind == Type::Kind::RvalueReference;
    if (kind == Entity::Kind::Variable) {
        /* [basic.def]/2: a declaration is a definition unless "it
           contains the extern specifier ... and neither an initializer nor
           a function-body" */
        definition = !s.extern_ || initialized;
        /* [ext:microsoft_declspec] dllimport (ignored on clang's target)
           still makes a declaration without an initializer a
           non-definition */
        if ((s.gnu_flags.has(GnuFlag::Dllimport) || declarator_dllimport) &&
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
        bool is_void = record.kind == Type::Kind::Fundamental &&
                       record.fundamental == FundamentalType::Void;
        /* [basic.def]/5: "In the definition of an object, the type of that
           object shall not be an incomplete type" */
        /* (one with an initializer is a definition, [basic.def]/2, extern
           too) */
        if (((definition && !initialized) &&
             (is_void ||
              (record.kind == Type::Kind::Array && !record.bound_known))) ||
            (is_void && initialized))
            return ill_formed_at_token(id,
                                       "in the definition of an object, the "
                                       "type of that object shall not be an "
                                       "incomplete type",
                                       "basic.def");
        /* an extern object of type cv void, no definition: [impl.clang]
           "variable has incomplete type 'void'" ([basic.types]/5 forbids
           only defining one) */
        if (is_void)
            return ill_formed_at_token(
                id, "a variable shall not have type void", "basic.types");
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
        if (record.kind == Type::Kind::ClassType) {
            require_complete(record.entity);
            if (definition && !entity_table[record.entity].details().size &&
                entity_table[record.entity].instantiation &&
                !entity_table[record.entity].defined) {
                /* [temp.inst]/2: a class template specialization named before
                   its template was defined (e.g. through a typedef) is
                   implicitly instantiated when an object of it is defined */
                uint32_t k = entity_table[record.entity].instantiation.index();
                EntityIndex t = instantiations.at_index(k).template_entity;
                TemplateRef ct = entity_table[t].template_record;
                if (ct && !instantiations.at_index(k).defining) {
                    EntityIndex done = record.entity;
                    /* (a copy: instantiate_class may grow template_arguments) */
                    OwnedArray<TemplateArgument> arguments;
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
            const Entity &c = entity_table[record.entity];
            if (c.kind != Entity::Kind::ClassType) {
                /* a class whose definition was not analysed: a lazily
                   declared specialization whose definition failed says why
                   (its instantiation's own refusal, [temp.inst]) */
                if (c.instantiation &&
                    instantiations[c.instantiation].class_ill_formed)
                    return ill_formed(declaration,
                                      "the class specialization this "
                                      "declaration needs is ill-formed",
                                      "temp.inst");
                /* (a member class of one, its deferred definition
                   ill-formed) */
                bool member_ill_formed = false;
                for (EntityIndex m : ill_formed_member_classes)
                    if (m == record.entity)
                        member_ill_formed = true;
                if (member_ill_formed)
                    return ill_formed(declaration,
                                      "the member class of a class template "
                                      "specialization this declaration needs "
                                      "is ill-formed",
                                      "temp.inst");
                AnalysisResult refused =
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
        QualifiedType element = type;
        while (type_table[element.unqualified()].kind == Type::Kind::Array)
            element = type_table[element.unqualified()].operand;
        if (type_table[element.unqualified()].kind == Type::Kind::ClassType)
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
    if (kind == Entity::Kind::TypedefName && definition)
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
    if (kind == Entity::Kind::TypedefName && !type.cv() && s.declares_class &&
        (record.kind == Type::Kind::ClassType ||
         record.kind == Type::Kind::Enumeration)) {
        Entity &c = entity_table[record.entity];
        if (!c.name && !c.details().linkage_name) {
            entity_table.set(c, &EntityDetails::linkage_name, name);
            c.linkage_of_name = Entity::Linkage::External;
            /* (and its unnamed member classes have it now,
               class_specifier) */
            for (EntityIndex k = record.entity + 1;
                 k.index() < entity_table.size(); k++) {
                Entity &m = entity_table[k];
                if (m.kind == Entity::Kind::ClassType && !m.name &&
                    !m.details().linkage_name && !m.details().lambda &&
                    m.enclosing &&
                    entity_table[m.enclosing].kind == Entity::Kind::ClassType &&
                    entity_table[m.enclosing].linkage_of_name ==
                        Entity::Linkage::External)
                    m.linkage_of_name = Entity::Linkage::External;
            }
        }
    }
    if (kind != Entity::Kind::Function && s.inline_ &&
        kind != Entity::Kind::Variable)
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
    Entity::Linkage implied = Entity::Linkage::External;
    if (kind == Entity::Kind::TypedefName)
        implied = Entity::Linkage::None;
    else if (s.static_)
        implied = Entity::Linkage::Internal;
    Qualifiers cv = cv_of(type_table, type);
    /* [dcl.link]/7: a declaration directly contained in a
       linkage-specification without braces is treated as if it contains
       the extern specifier "for the purpose of determining the linkage of
       the declared name", so a const variable of it keeps external
       linkage */
    bool const_object = kind == Entity::Kind::Variable && cv.has(cv_const) &&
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
    if (in_unnamed && implied == Entity::Linkage::External && !c_language)
        implied = Entity::Linkage::Internal;
    /* [over.pre]/1: "When two or more different declarations are specified
       for a single name in the same scope, that name is said to be
       overloaded"; [over.load]/1: "Not all function declarations can be
       overloaded."  A function of the name with the same parameter-type-list
       is the one this declaration redeclares; with none, it declares another
       function of the set */
    EntityIndex overloads = 0;
    /* [basic.scope.declarative]/4, [temp.over]/1: a function declared after a
       function template of the name in the same scope: the name is held by
       the template (function_template_definition), the function one of the
       non-template functions a call of it weighs (template_name_functions);
       a declaration of one of them with the same parameters redeclares it */
    EntityIndex held_name = 0;
    if (prior && kind == Entity::Kind::Function && !qualified &&
        entity_table[prior].kind == Entity::Kind::None &&
        entity_table[prior].held_by_template &&
        entity_table[prior].enclosing == scope && (!c_language || joined_set)) {
        /* (only while a usable template holds it) */
        bool usable = false;
        const RecordChains &chains = held_templates();
        for (uint32_t i = chains.first(prior); i; i = chains.after(i))
            if (!function_templates[TemplateRef::from_number(i)].unusable)
                usable = true;
        if (!usable)
            return not_supported_because(
                declaration, "basic.scope.declarative",
                "a function beside an unusable function template of its name");
        held_name = prior;
        prior = 0;
        for (const TemplateNameFunction &x : template_name_functions)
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
                TemplateNameFunction x;
                x.name = held_name;
                x.function = prior;
                template_name_functions.append(x);
            }
        }
    }
    if (prior && kind == Entity::Kind::Function &&
        entity_table[prior].kind == Entity::Kind::Function) {
        /* [ext:gnu_attributes] [impl.clang] a function with clang's
           enable_if is another than one of the same parameters without */
        EntityIndex same = 0;
        for (EntityIndex o = prior; o && !same;
             o = entity_table[o].details().next_overload)
            if (same_parameters(type_table, entity_table[o].type.unqualified(),
                                type.unqualified()) &&
                entity_table[o].gnu_flags.has(GnuFlag::EnableIf) ==
                    s.gnu_flags.has(GnuFlag::EnableIf))
                same = o;
        /* a function declared before by a friend declaration only
           ([namespace.memdef]/3), whose name is bound to others */
        if (!same && !qualified) {
            /* [namespace.memdef]/3, [class.friend]/6: the definition (or
               redeclaration) in the namespace is of the function the friend
               declaration declared there; it now joins the name's set */
            EntityIndex u = declared_unbound(scope, name, type);
            if (u) {
                if (entity_table[prior].named_by_using ||
                    entity_table[u].details().next_overload)
                    return not_supported_because(
                        declaration, "class.friend",
                        "a friend-declared function that cannot join the "
                        "overload set");
                EntityIndex last = prior;
                while (entity_table[last].details().next_overload)
                    last = entity_table[last].details().next_overload;
                entity_table.set(entity_table[last],
                                 &EntityDetails::next_overload, u);
                entity_table.set(entity_table[u], &EntityDetails::hidden_type,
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
            for (EntityIndex o : overloads_of(prior))
                if (c_language && !s.static_ && !in_unnamed &&
                    !s.gnu_flags.has(GnuFlag::Overloadable) &&
                    entity_table[o].c_language_linkage &&
                    entity_table[o].linkage_of_name !=
                        Entity::Linkage::Internal)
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
        Entity &e = entity_table[prior];
        /* declared by a declaration not analysed (hold_names): the
           detail names the reason, which --why follows to that declaration */
        /* [basic.scope.declarative]/4: a variable template's name (held)
           is no variable's or function's of the scope: clang's
           "redefinition as different kind of symbol" */
        if (e.kind == Entity::Kind::None && variable_template_of(prior) &&
            e.enclosing == scope && !entity_table.bound_by_using(scope, name))
            return ill_formed_at_token(id,
                                       "declarations of the same name in a "
                                       "declarative region shall refer to "
                                       "the same entity: a variable "
                                       "template's name",
                                       "basic.scope.declarative");
        if (e.kind == Entity::Kind::None) {
            AnalysisResult refused =
                not_supported(declaration, "basic.scope.declarative");
            if (e.details().held_by == EntityDetails::HeldCause::Refused)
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
        if (kind == Entity::Kind::TypedefName) {
            /* [dcl.typedef]/6: "In a given scope, a typedef specifier shall
               not be used to redeclare the name of any type declared in
               that scope to refer to a different type." */
            if (!(e.type == type)) {
                /* a specialization whose definition failed (one named
                   only is defined when used, [temp.inst]/2) is no known
                   type to compare */
                const struct Type &was = type_table[e.type.unqualified()];
                const struct Type &now = type_table[type.unqualified()];
                if ((was.kind == Type::Kind::ClassType &&
                     entity_table[was.entity].kind !=
                         Entity::Kind::ClassType) ||
                    (now.kind == Type::Kind::ClassType &&
                     entity_table[now.entity].kind != Entity::Kind::ClassType))
                    return not_supported_because(
                        declaration, "temp.inst",
                        "a typedef redeclared with an unanalysed class "
                        "specialization");
                /* decltype of a name no rules hold has a dependent type
                   of its own, which compares with nothing */
                if (was.kind == Type::Kind::Dependent ||
                    now.kind == Type::Kind::Dependent)
                    return not_supported_because(
                        declaration, "dcl.typedef",
                        "a typedef redeclared with a dependent type");
                return ill_formed_at_token(id,
                                           "a typedef specifier shall not be "
                                           "used to redeclare the name of a "
                                           "type to refer to a different type",
                                           "dcl.typedef");
            }
        } else if (kind == Entity::Kind::Function) {
            /* (a function of the same parameters: overloads above) */
            if (e.implicit && e.operator_function &&
                e.details().implemented == PreprocessingOpOrPunc::EqualEqual)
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
                            ExceptionSpecification::Allowance::Implicit &&
                        e.operator_function &&
                        (e.details().implemented ==
                             PreprocessingOpOrPunc::Spaceship ||
                         e.details().implemented ==
                             PreprocessingOpOrPunc::EqualEqual);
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
           one definition of any variable, function" ([ext.clang] a
           function's versions, target_version, each defined once) */
        /* ([impl.clang] a function's second definition: an error, the
           function still the one the first declared, its other overloads
           unaffected) */
        bool redefinition = definition && e.defined &&
                            !(kind == Entity::Kind::Function &&
                              another_function_version(prior, declaration));
        if (redefinition && kind == Entity::Kind::Function &&
            e.kind == Entity::Kind::Function)
            static_cast<void>(recovered_error_at(
                id,
                "no translation unit shall contain more than one definition "
                "of any variable or function",
                "basic.def.odr"));
        else if (redefinition)
            return ill_formed_at_token(id,
                                       "no translation unit shall contain "
                                       "more than one definition of any "
                                       "variable or function",
                                       "basic.def.odr");
        if (kind == Entity::Kind::Function &&
            e.kind == Entity::Kind::Function) {
            VTRY(r, constexpr_redeclaration(id, prior, s.constexpr_));
            /* [dcl.fct.default]/4: a friend declaration that specifies a
               default argument is the function's only declaration */
            for (EntityIndex f : friend_default_functions)
                if (f == prior)
                    static_cast<void>(recovered_error_at(
                        id,
                        "a friend declaration specifying a default argument "
                        "shall be the only declaration of the function",
                        "dcl.fct.default"));
        }
        /* [dcl.stc]/6: "The linkages implied by successive declarations for
           a given entity shall agree." */
        if (implied == Entity::Linkage::Internal && !in_unnamed &&
            e.linkage_of_name == Entity::Linkage::External &&
            kind == Entity::Kind::Function &&
            s.gnu_flags.has(GnuFlag::Overloadable)) {
            /* clang's __attribute__((overloadable)) (glibc _FORTIFY_SOURCE=2):
               a static inline fortify wrapper over an extern C declaration */
        } else if (implied == Entity::Linkage::Internal && !in_unnamed &&
                   e.linkage_of_name == Entity::Linkage::External &&
                   tokens.files.behavior.microsoft_extensions) {
            /* Microsoft's extension: the name keeps its external linkage */
            VTRY(r, extension_used(DiagnosticId::SemaStaticAfterNonStatic, id));
        } else if (implied == Entity::Linkage::Internal && !in_unnamed &&
                   e.linkage_of_name == Entity::Linkage::External)
            return ill_formed_at_token(id,
                                       "the linkages implied by successive "
                                       "declarations for a given entity "
                                       "shall agree",
                                       "dcl.stc");
        if (definition)
            e.defined = true;
        /* the bound a later declaration gives an array */
        if (type_table[type.unqualified()].kind == Type::Kind::Array &&
            type_table[type.unqualified()].bound_known)
            e.type = type;
        entity_table.add_declaration(prior, declaration);
        declared_entity = prior;
    } else {
        if (const_object)
            implied = Entity::Linkage::Internal;
        /* [basic.link]/4.3: an unnamed class without a typedef name for
           linkage purposes ([dcl.typedef]/9) has no name for linkage; a
           variable of its type is [basic.link]/8's "entity with no
           linkage" type's, which [impl.clang] clang gives internal linkage */
        bool unnamed_type = false;
        if (kind == Entity::Kind::Variable &&
            implied == Entity::Linkage::External &&
            unnamed_class_object(type)) {
            implied = Entity::Linkage::Internal;
            unnamed_type = true;
        }
        /* [impl.clang] a function or variable whose type is made of a
           class or enumeration of an unnamed namespace cannot be named in
           another translation unit: its symbol is local */
        if ((kind == Entity::Kind::Variable ||
             kind == Entity::Kind::Function) &&
            implied == Entity::Linkage::External && !c_language &&
            type_without_external_linkage(type)) {
            implied = Entity::Linkage::Internal;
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
        for (EntityIndex o : overloads_of(overloads))
            if (entity_table[o].named_by_using)
                shared = true;
        EntityIndex e = entity_table.make(kind, name, scope);
        entity_table.set(entity_table[e], &EntityDetails::hidden_type, hides);
        entity_table[e].unnamed_type_linkage = unnamed_type;
        entity_table[e].type = type;
        entity_table[e].linkage_of_name = implied;
        entity_table[e].defined = definition;
        if (kind == Entity::Kind::Function)
            entity_table[e].exceptions = exceptions;
        entity_table.add_declaration(e, declaration);
        if (overloads && shared) {
            entity_table.set(entity_table[e], &EntityDetails::next_overload,
                             overloads);
            entity_table.set(entity_table[e], &EntityDetails::hidden_type,
                             entity_table[overloads].details().hidden_type);
            entity_table.bind(scope, name, e);
        } else if (overloads) {
            /* another function of the set: last in its chain, the name
               still bound to the first */
            EntityIndex last = overloads;
            while (entity_table[last].details().next_overload)
                last = entity_table[last].details().next_overload;
            entity_table.set(entity_table[last], &EntityDetails::next_overload,
                             e);
            entity_table.set(entity_table[e], &EntityDetails::hidden_type,
                             entity_table[overloads].details().hidden_type);
        } else if (held_name) {
            TemplateNameFunction x;
            x.name = held_name;
            x.function = e;
            template_name_functions.append(x);
        } else {
            if (using_tail)
                entity_table.set(entity_table[e], &EntityDetails::next_overload,
                                 using_tail);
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
        entity_table[declared_entity].kind == Entity::Kind::Function) {
        entity_table[declared_entity].inline_ = true;
        entity_table[declared_entity].constexpr_ = true;
        entity_table[declared_entity].immediate = s.consteval_;
    }
    DeclaredName d;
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
    return AnalysisResult::WellFormed;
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
AnalysisResult
SemanticAnalysis::compatible_exceptions(TokenIndex id, EntityIndex prior,
                                        ExceptionSpecification now)
{
    ExceptionSpecification before = entity_table[prior].exceptions;
    /* (an entity whose specification is not recorded: an implicitly
       declared one but a deallocation function) */
    if (before.allows == ExceptionSpecification::Allowance::Implicit ||
        before.allows == ExceptionSpecification::Allowance::Unknown ||
        now.allows == ExceptionSpecification::Allowance::Unknown ||
        same_exceptions(before, now))
        return AnalysisResult::WellFormed;
    /* [impl.clang] a declaration without one keeps the first's
       (-Wmissing-exception-spec: an error clang recovers from, as the
       type's check above does for noexcept) */
    if (!now.written)
        return AnalysisResult::WellFormed;
    /* [impl.clang] before C++17 the specification is no part of the type:
       an error clang recovers from without making the declaration invalid,
       which redeclares the function */
    if (!tokens.files.behavior.has(
            LanguageFeature::ExceptionSpecificationInType)) {
        return AnalysisResult::WellFormed;
    }
    return mismatched_exceptions(id);
}

/* [except.spec]/4 not met at id: an error, or [impl.clang] with Microsoft's
   extensions or in a system header clang's warning (-Wmicrosoft-exception-
   spec), the later declaration's specification taken */
AnalysisResult SemanticAnalysis::mismatched_exceptions(TokenIndex id)
{
    if (in_system_header(id) || tokens.files.behavior.microsoft_extensions)
        return recoverable_extension_used(
            DiagnosticId::SemaMismatchedExceptionSpecification, id);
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
VNOINLINE AnalysisResult SemanticAnalysis::using_function_conflict(
    TokenIndex id, EntityIndex prior, EntityIndex scope, Entity::Kind kind,
    QualifiedType type)
{
    if (kind != Entity::Kind::Function || instantiating ||
        class_instantiating || instantiation_depth ||
        entity_table[prior].kind != Entity::Kind::Function)
        return AnalysisResult::WellFormed;
    /* ([basic.link]/6: a block's function declaration declares a function
       of the innermost enclosing namespace, the same function as that
       namespace's) */
    EntityIndex home = scope;
    if (!is_namespace(scope) &&
        entity_table[scope].kind != Entity::Kind::ClassType)
        home = enclosing_namespace(scope);
    OwnedArray<EntityIndex> introduced;
    overload_set(prior, introduced);
    for (EntityIndex f : introduced)
        if (entity_table[f].kind == Entity::Kind::Function &&
            entity_table[f].enclosing != home &&
            same_parameters(type_table, entity_table[f].type.unqualified(),
                            type.unqualified()))
            return ill_formed_at_token(
                id,
                "a function declaration with the same name and "
                "parameter-type-list as a function introduced by a "
                "using-declaration, which does not declare the same "
                "function, is ill-formed",
                "namespace.udecl");
    return AnalysisResult::WellFormed;
}

/* [dcl.constexpr]/1: every redeclaration must repeat constexpr. */
AnalysisResult SemanticAnalysis::constexpr_redeclaration(TokenIndex id,
                                                         EntityIndex prior,
                                                         bool specified)
{
    if (entity_table[prior].constexpr_ != specified)
        return ill_formed_at_token(id,
                                   "all declarations of a constexpr function "
                                   "shall contain the constexpr specifier",
                                   "dcl.constexpr");
    return AnalysisResult::WellFormed;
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
AnalysisResult SemanticAnalysis::declare_in_block_with_linkage(
    SyntaxRef declaration, TokenIndex id, Entity::Kind kind, QualifiedType type,
    const Specified &s, bool initialized, EntityIndex &declared_entity)
{
    uint32_t name = tokens.identifier(id);
    EntityIndex block = current_scope;
    EntityIndex space = enclosing_namespace(block);
    /* [dcl.stc]/4: "There can be no static function declarations within a
       block" */
    if (kind == Entity::Kind::Function && s.static_)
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
    if ((s.constexpr_ && kind != Entity::Kind::Function) ||
        function_qualified())
        return not_supported_because(
            declaration, "basic.link",
            "a constexpr or cv-qualified block declaration with linkage");
    if (kind == Entity::Kind::Variable) {
        const struct Type &record = type_table[type.unqualified()];
        if (record.kind == Type::Kind::ClassType &&
            entity_table[record.entity].kind != Entity::Kind::ClassType)
            return not_supported_because(
                declaration, "class.pre",
                "a block extern variable of an unanalysed class");
        if (record.kind == Type::Kind::Fundamental &&
            record.fundamental == FundamentalType::Void)
            return not_supported_because(
                declaration, "basic.types",
                "a block extern variable of type void");
    }
    /* the variable redeclared with another major array bound */
    bool rebound = false;
    /* whether the entity e is what this declaration would redeclare */
    auto matches = [&](EntityIndex e, AnalysisResult &r) {
        const Entity &x = entity_table[e];
        r = AnalysisResult::WellFormed;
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
        if (kind == Entity::Kind::Function) {
            if (!same_parameters(type_table, x.type.unqualified(),
                                 type.unqualified())) {
                /* another function of the name: an overload */
                r = not_supported_because(
                    declaration, "over",
                    "a block-scope overload of a function with linkage");
                return false;
            }
            r = constexpr_redeclaration(id, e, s.constexpr_);
            if (r != AnalysisResult::WellFormed)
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
           the type the name has in this scope only (block_types) */
        if (!(x.type == type))
            rebound = true;
        return true;
    };
    EntityIndex target = 0;
    EntityIndex here = entity_table.find(block, name);
    /* [namespace.udecl]/14's "declare the same function": the function of
       the innermost enclosing namespace that the block's using-declaration
       introduced, declared again with its parameters (cwg1's k: using
       cwg1::i; void i(int = 1);), is redeclared, as without the using */
    if (here && kind == Entity::Kind::Function &&
        entity_table.bound_by_using(block, name) &&
        entity_table[here].kind == Entity::Kind::Function &&
        entity_table[here].enclosing == space &&
        !entity_table[here].details().next_overload &&
        same_parameters(type_table, entity_table[here].type.unqualified(),
                        type.unqualified())) {
        AnalysisResult r = AnalysisResult::WellFormed;
        if (!matches(here, r))
            return r;
        target = here;
    } else if (here) {
        const Entity &x = entity_table[here];
        if (x.kind == Entity::Kind::None ||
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
    /* (the namespace's name is a using-declaration's, ignored) */
    bool using_ignored = false;
    LookupResult visible;
    if (!target)
        visible = lookup_unqualified(name, LookupFilter::Any);
    /* [basic.scope.pdecl]: a variable the namespace declares after this
       block (OpenTTD's table/signal_data.h defines _signal_on_track after
       the inline function declaring it extern) is not there yet: the lookup
       of an inline function's body at the end of the unit finds it
       unknown, which it is not for a declaration of the block */
    if (visible.unknown && visible.declared_late && !visible.ambiguous)
        visible = LookupResult();
    if (visible.unknown || visible.ambiguous)
        return not_supported_because(
            declaration, "basic.link",
            "a block extern whose name lookup is unknown or ambiguous");
    if (visible.entity) {
        const Entity &x = entity_table[visible.entity];
        bool has_linkage = (x.kind == Entity::Kind::Function ||
                            x.kind == Entity::Kind::Variable) &&
                           is_namespace(x.enclosing);
        if (has_linkage && x.enclosing == space) {
            /* found there, or through a block's declaration of it; not
               through a using-declaration or using-directive */
            if (entity_table.bound_by_using(visible.found_in, name) ||
                (is_namespace(visible.found_in) && visible.found_in != space))
                return not_supported_because(declaration, "basic.link",
                                             "a block extern found through a "
                                             "using declaration or directive");
            AnalysisResult r{};
            /* [over.dcl]/1 ff.: a function of another signature is another
               function of the name, an overload, which hides the outer
               scope's functions: [basic.scope.block]/2 */
            EntityIndex same = visible.entity;
            if (kind == Entity::Kind::Function) {
                OwnedArray<EntityIndex> functions;
                overload_set(visible.entity, functions);
                same = {};
                for (EntityIndex f : functions)
                    if (entity_table[f].kind == Entity::Kind::Function &&
                        same_parameters(type_table,
                                        entity_table[f].type.unqualified(),
                                        type.unqualified()))
                        same = f;
            }
            /* [basic.link]/6: one of the namespace's functions of the name
               that the block's overloads hide is still what a declaration
               of its signature would redeclare */
            if (!same && kind == Entity::Kind::Function) {
                OwnedArray<EntityIndex> namespace_functions;
                if (EntityIndex member = entity_table.find(space, name))
                    overload_set(member, namespace_functions);
                for (EntityIndex f : block_declared)
                    if (entity_table[f].enclosing == space &&
                        entity_table[f].name == name)
                        namespace_functions.append(f);
                for (EntityIndex f : namespace_functions)
                    if (entity_table[f].kind == Entity::Kind::Function &&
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
        } else if (visible.found_in == space && has_linkage &&
                   x.enclosing != space && x.kind != kind &&
                   entity_table.bound_by_using(space, name)) {
            /* [basic.link]/6: an entity of another namespace that the
               namespace's using-declaration names is "declared outside the
               innermost enclosing namespace scope", ignored: of another
               kind it is no redeclaration either, and the block declares
               a new entity of the namespace */
            using_ignored = true;
        } else if ((!is_namespace(visible.found_in) &&
                    entity_table[visible.found_in].kind !=
                        Entity::Kind::ClassType) ||
                   visible.found_in == space) {
            /* a local name that hides the namespace's, a using-declaration
               in a block, or a name of the namespace that is no function
               or variable: what the declaration then declares has no
               rules yet */
            return not_supported_because(
                declaration, "basic.link",
                "a block extern of a name hidden or of another kind");
        }
        /* else: an entity of an outer namespace or a class's member,
           which is ignored ([basic.link]/6: "ignoring entities declared
           outside the innermost enclosing namespace scope") */
    }
    if (!target && !overloading) {
        /* the name is not visible: one a block declared before, or (a
           name hidden by nothing) one of the namespace */
        bool other_overload = false;
        for (EntityIndex e : block_declared)
            if (entity_table[e].enclosing == space &&
                entity_table[e].name == name) {
                /* (a function of another signature is an overload) */
                if (kind == Entity::Kind::Function &&
                    entity_table[e].kind == Entity::Kind::Function &&
                    !same_parameters(type_table,
                                     entity_table[e].type.unqualified(),
                                     type.unqualified()))
                    other_overload = true;
                else
                    target = e;
            }
        if (!target && other_overload)
            overloading = true;
        EntityIndex member = entity_table.find(space, name);
        /* [basic.link]/7: the function the block declares is the
           namespace's, one that lookup did not find because the
           namespace declares it after the inline function whose body this
           is (libstdc++'s std::__terminate declaring std::terminate before
           <exception> does): the one of its signature */
        if (!target && !overloading && member && !using_ignored &&
            kind == Entity::Kind::Function &&
            entity_table[member].kind == Entity::Kind::Function) {
            OwnedArray<EntityIndex> declared;
            overload_set(member, declared);
            for (EntityIndex f : declared)
                if (entity_table[f].kind == Entity::Kind::Function &&
                    entity_table[f].enclosing == space &&
                    same_parameters(type_table,
                                    entity_table[f].type.unqualified(),
                                    type.unqualified()))
                    target = f;
            if (!target)
                overloading = true;
        }
        /* the variable the block declares is the namespace's, declared
           after the inline function (visible.declared_late) */
        if (!target && !overloading && member && !using_ignored &&
            kind == Entity::Kind::Variable &&
            entity_table[member].kind == Entity::Kind::Variable &&
            entity_table[member].enclosing == space)
            target = member;
        if (!target && !overloading && member && !using_ignored)
            /* hidden by an outer namespace's name found first? not so:
               lookup would have found it */
            return not_supported_because(declaration, "basic.link",
                                         "a block extern of a namespace member "
                                         "that lookup did not find");
        if (target) {
            AnalysisResult r{};
            if (!matches(target, r))
                return r;
        }
    }
    if (!target) {
        target = entity_table.make(kind, name, space);
        Entity &made = entity_table[target];
        made.type = type;
        if (kind == Entity::Kind::Function && s.constexpr_) {
            made.constexpr_ = true;
            made.inline_ = true;
        }
        made.linkage_of_name = Entity::Linkage::External;
        /* a function whose parameters name a template argument: a call of
           it is the specialization's, as a local variable of such a type */
        made.argument_bound = kind == Entity::Kind::Function && argument_named;
        /* [basic.link]/4: within an unnamed namespace, internal */
        if (within_unnamed_namespace(space))
            made.linkage_of_name = Entity::Linkage::Internal;
        /* [dcl.link]/5 */
        if (c_language && !(kind == Entity::Kind::Function &&
                            s.gnu_flags.has(GnuFlag::Overloadable)))
            entity_table.give_c_linkage(target);
        block_declared.append(target);
    }
    if (s.inline_)
        return ill_formed_at_token(id,
                                   "the inline specifier shall not appear on "
                                   "a block scope declaration",
                                   "dcl.inline");
    if (rebound) {
        VTRY(r, block_array_type(id, block, target, type));
    }
    entity_table.add_declaration(target, declaration);
    if (kind == Entity::Kind::Function) {
        UsingHiddenType b;
        b.scope = block;
        b.name = name;
        block_function_scopes.append(b);
    }
    if (here && overloading) {
        /* another function of the name this block declared: it follows
           them in the block's overload set */
        EntityIndex last = here;
        while (entity_table[last].details().next_overload)
            last = entity_table[last].details().next_overload;
        if (last != target)
            entity_table.set(entity_table[last], &EntityDetails::next_overload,
                             target);
    } else {
        entity_table.bind(block, name, target);
    }
    declared_entity = target;
    DeclaredName d;
    d.declaration = declaration;
    d.outermost = current_declaration;
    d.entity = target;
    d.id = id;
    d.kind = kind;
    d.type = type;
    d.claimable = declarations_claimable;
    declared_names.append(d);
    return AnalysisResult::WellFormed;
}

/*
 * [dcl.array]/8: a block's declaration of a namespace's array variable
 * whose type differs from the variable's by a major array bound: the type
 * the block's name has (an omitted bound is the one an earlier declaration
 * of this block gave).  [basic.link]/11: [impl.clang] a bound a block gives
 * is the variable's; another block giving another one is an error.
 */
AnalysisResult SemanticAnalysis::block_array_type(TokenIndex id,
                                                  EntityIndex block,
                                                  EntityIndex variable,
                                                  QualifiedType type)
{
    bool bounded = type_table[type.unqualified()].bound_known;
    /* (this block's record, + 1) */
    size_t here = 0;
    for (size_t i = 0; i < block_types.size(); i++) {
        const BlockType &b = block_types[i];
        if (b.entity != variable)
            continue;
        if (b.scope == block)
            here = i + 1;
        if (bounded && type_table[b.type.unqualified()].bound_known &&
            !(b.type == type))
            return ill_formed_at_token(id,
                                       "the types specified by all "
                                       "declarations referring to a given "
                                       "variable shall be identical",
                                       "basic.link");
    }
    if (here) {
        BlockType &earlier = block_types[here - 1];
        if (bounded || !type_table[earlier.type.unqualified()].bound_known)
            earlier.type = type;
        return AnalysisResult::WellFormed;
    }
    /* (declared in this block before with the variable's own type) */
    if (!bounded &&
        entity_table.find(block, entity_table[variable].name) == variable)
        return AnalysisResult::WellFormed;
    block_types.append({.scope = block, .entity = variable, .type = type});
    return AnalysisResult::WellFormed;
}

QualifiedType SemanticAnalysis::block_type_of(EntityIndex variable) const
{
    QualifiedType type = entity_table[variable].type;
    if (block_types.empty())
        return type;
    for (EntityIndex s = current_scope; s && !is_namespace(s);
         s = entity_table[s].enclosing)
        for (const BlockType &b : block_types)
            if (b.scope == s && b.entity == variable)
                return b.type;
    return type;
}

void SemanticAnalysis::no_claims_after_hiding(uint32_t name)
{
    LookupResult outer = lookup_unqualified(name, LookupFilter::Any);
    if (!outer.entity && !outer.unknown && !outer.ambiguous)
        return;
    /* the expressions of the declaration (in a block: of the statement)
       analysed so far */
    for (size_t i = expressions.size(); i-- > 0;) {
        AnalysedExpression &x = expressions[i];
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
AnalysisResult SemanticAnalysis::declare_local(SyntaxRef declaration,
                                               TokenIndex id, Entity::Kind kind,
                                               QualifiedType type,
                                               const Specified &s,
                                               EntityIndex &declared_entity)
{
    uint32_t name = tokens.identifier(id);
    EntityIndex scope = current_scope;
    EntityIndex prior = entity_table.find(scope, name);
    /* the class or enumeration of the block the name hides (declare) */
    EntityIndex hides = declaration_hides;
    if (hides)
        prior = 0;
    if (prior) {
        const Entity &e = entity_table[prior];
        if (e.kind == Entity::Kind::None)
            return not_supported_because(declaration, "basic.scope.declarative",
                                         "a local redeclaration of a name from "
                                         "an unanalysed declaration");
        /* C++26's name-independent declarations (P2169, not in C++20): a
           variable named _ may be declared again */
        OwnedBuffer spelling;
        tokens.spelling(id, spelling.get());
        if (spelling.size() == 1 && spelling.data()[0] == '_')
            return not_supported_because(
                declaration, "basic.scope.declarative",
                "a second declaration of the name _ in a block");
        /* [dcl.typedef]/6: "In a given non-class scope, a typedef
           specifier can be used to redeclare the name of any type declared
           in that scope to refer to the type to which it already refers." */
        if (e.kind == Entity::Kind::TypedefName &&
            kind == Entity::Kind::TypedefName) {
            if (!(e.type == type) &&
                (type_table[e.type.unqualified()].kind ==
                     Type::Kind::Dependent ||
                 type_table[type.unqualified()].kind == Type::Kind::Dependent))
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
            return AnalysisResult::WellFormed;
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
    EntityIndex conflicts = entity_table[scope].conflicts;
    if (conflicts) {
        EntityIndex other = entity_table.find(conflicts, name);
        /* [basic.scope.block]/2: "If a declaration that is not a name-independent declaration and that binds a
           name in the block scope S of a ... handler of a function-try-block potentially conflicts with a
           declaration whose target scope is the parent scope of S, the program is ill-formed": the
           outermost block of a handler whose scope conflicts with the parameters' */
        EntityIndex outer = entity_table[conflicts].conflicts;
        if (!other && outer && entity_table[outer].parameter_scope &&
            !entity_table[conflicts].parameter_scope) {
            other = entity_table.find(outer, name);
            if (other)
                conflicts = outer;
        }
        if (other && entity_table[other].kind == Entity::Kind::None)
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
    EntityIndex e = entity_table.make(kind, name, scope);
    entity_table.set(entity_table[e], &EntityDetails::hidden_type, hides);
    entity_table[e].type = type;
    entity_table[e].argument_bound =
        argument_named && argument_bound_type(type);
    entity_table[e].linkage_of_name = Entity::Linkage::None;
    entity_table[e].defined = kind == Entity::Kind::Variable;
    /* [basic.stc.auto]/1: "Variables that belong to a block or parameter
       scope and are not explicitly declared static, thread_local, or
       extern have automatic storage duration." */
    entity_table[e].automatic =
        kind == Entity::Kind::Variable && !s.static_ && !s.c11_thread_local;
    entity_table.add_declaration(e, declaration);
    entity_table.bind(scope, name, e);
    declared_entity = e;
    DeclaredName d;
    d.declaration = declaration;
    d.outermost = current_declaration;
    d.entity = declared_entity;
    d.id = id;
    d.kind = kind;
    d.type = type;
    d.claimable = declarations_claimable;
    declared_names.append(d);
    return AnalysisResult::WellFormed;
}

EntityIndex SemanticAnalysis::open_scope(EntityIndex conflicts, bool parameters)
{
    EntityIndex s =
        entity_table.make(Entity::Kind::BlockScope, 0, current_scope);
    entity_table[s].conflicts = conflicts;
    entity_table[s].parameter_scope = parameters;
    current_scope = s;
    return s;
}

/*
 * [ext.clang] function multiversioning: target_version("FEATURES") on a
 * definition makes it one version of its function, chosen at run time.
 * The version's string-literal, read from the declaration's tokens before
 * its body; false without one.
 */
bool SemanticAnalysis::function_version(SyntaxRef declaration,
                                        OwnedBuffer &version) const
{
    for (TokenIndex t = declaration.first_token();
         t + 3 < declaration.end_token(); t++) {
        if (is_operator(tokens[t], PreprocessingOpOrPunc::LeftBrace))
            return false;
        if (tokens[t].kind != TokenKind::Identifier ||
            !is_operator(tokens[t + 1],
                         PreprocessingOpOrPunc::LeftParenthesis) ||
            tokens[t + 2].literal != LiteralKind::StringLiteral)
            continue;
        OwnedBuffer name;
        tokens.spelling(t, name.get());
        if (name.size() != 14 || memcmp(name.data(), "target_version", 14))
            continue;
        tokens.spelling(t + 2, version.get());
        return true;
    }
    return false;
}

/* [ext.clang] the form of a version analysed: a definition at namespace
   scope, outside a template and a linkage-specification, neither inline,
   constexpr nor extern, with no exception specification or placeholder
   return type, of '+'-separated features clang knows ([impl.clang] its
   AArch64 FMV names) */
bool SemanticAnalysis::plain_function_version(SyntaxRef declaration,
                                              TokenIndex id,
                                              const OwnedBuffer &version,
                                              const Specified &s,
                                              bool definition) const
{
    if (!definition || s.inline_ || s.constexpr_ || s.extern_ || s.friend_ ||
        !is_namespace(current_scope) ||
        !current_declaration.is(SyntaxKind::FunctionDefinition))
        return false;
    /* (every earlier declaration of its name a version's definition) */
    if (EntityIndex prior =
            entity_table.find(current_scope, tokens.identifier(id))) {
        const Entity &x = entity_table[prior];
        if (x.kind != Entity::Kind::Function || x.c_language_linkage ||
            x.details().next_overload || !x.first_declaration)
            return false;
        for (uint32_t d = x.first_declaration; d;) {
            SyntaxRef other = entity_table.declaration(d).node;
            OwnedBuffer theirs;
            if (!other.is(SyntaxKind::FunctionDefinition) ||
                !function_version(other, theirs))
                return false;
            if (d == x.last_declaration)
                break;
            d = entity_table.declaration(d).next;
        }
    }
    for (TokenIndex t = declaration.first_token(); t < declaration.end_token();
         t++) {
        if (is_operator(tokens[t], PreprocessingOpOrPunc::LeftBrace))
            break;
        if (tokens[t].kind != TokenKind::Identifier &&
            tokens[t].kind != TokenKind::Keyword)
            continue;
        OwnedBuffer word;
        tokens.spelling(t, word.get());
        static constexpr auto refused = std::to_array<const char *>(
            {"auto", "decltype", "noexcept", "throw", "consteval"});
        for (const char *k : refused)
            if (word.size() == strlen(k) &&
                !memcmp(word.data(), k, word.size()))
                return false;
    }
    static constexpr auto known = std::to_array<const char *>(
        {"default",    "rng",        "flagm",        "flagm2",    "fp16fml",
         "dotprod",    "sm4",        "rdm",          "lse",       "fp",
         "simd",       "crc",        "sha2",         "sha3",      "aes",
         "fp16",       "dit",        "dpb",          "dpb2",      "jscvt",
         "fcma",       "rcpc",       "rcpc2",        "rcpc3",     "frintts",
         "i8mm",       "bf16",       "sve",          "f32mm",     "f64mm",
         "sve2",       "sve2-aes",   "sve2-bitperm", "sve2-sha3", "sve2-sm4",
         "sme",        "sb",         "ssbs",         "bti",       "wfxt",
         "sme-f64f64", "sme-i16i64", "sme2",         "mops",      "memtag",
         "cssc"});
    /* the literal's characters between its quotes, '+'-separated */
    const char *v = version.data();
    size_t n = version.size();
    if (n < 3 || v[0] != '"' || v[n - 1] != '"')
        return false;
    size_t start = 1;
    for (size_t i = 1; i < n; i++) {
        if (v[i] != '+' && i != n - 1)
            continue;
        bool found = false;
        for (const char *k : known)
            found = found || (i - start == strlen(k) &&
                              !memcmp(v + start, k, i - start));
        if (!found)
            return false;
        start = i + 1;
    }
    return true;
}

/* [ext.clang] a definition of function f that is a version no earlier
   definition of f is: f is multiversioned (each version's definition is
   analysed; lowering refuses the function) */
bool SemanticAnalysis::another_function_version(EntityIndex f,
                                                SyntaxRef declaration)
{
    OwnedBuffer mine;
    if (!function_version(declaration, mine))
        return false;
    const Entity &x = entity_table[f];
    for (uint32_t d = x.first_declaration; d;) {
        SyntaxRef other = entity_table.declaration(d).node;
        OwnedBuffer theirs;
        if (other.is(SyntaxKind::FunctionDefinition) &&
            (!function_version(other, theirs) ||
             (theirs.size() == mine.size() &&
              !memcmp(theirs.data(), mine.data(), mine.size()))))
            return false;
        if (d == x.last_declaration)
            break;
        d = entity_table.declaration(d).next;
    }
    bool known = false;
    for (EntityIndex g : multiversioned_functions)
        known = known || g == f;
    if (!known)
        multiversioned_functions.append(f);
    return true;
}

} // namespace cplusplus
