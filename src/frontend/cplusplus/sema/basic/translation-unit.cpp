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
    Optional<sema::Class> k = element_class(t);
    return k && k->declared() && !k.value().entity().name &&
           !k.value().entity().details().linkage_name;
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
    for (sema::Declared e : analysis.unit_local_touched)
        analysis.unit_local_memo[e.index().index()] = 0;
    analysis.unit_local_touched.clear();
}

/* [basic.link]/4: whether a is a template argument no other translation unit
   can name (the query above memoizes entities across one argument list) */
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
            const sema::Declared named = declared_of_field(a.value);
            /* [impl.clang] (a local static of a function no other
               translation unit defines, neither inline nor a
               specialization: clang keeps the specialization to this
               unit) */
            const Entity &named_entity = named.entity();
            if (named_entity.kind == Entity::Kind::Variable &&
                !named_entity.automatic) {
                Optional<sema::Scope> owner =
                    optional_scope(index_of(named.enclosing_function()));
                if (owner && !owner.value().entity().instantiation &&
                    (!owner.value().entity().inline_ ||
                     owner.value().entity().linkage_of_name ==
                         Entity::Linkage::Internal))
                    return true;
            }
            return named_entity.linkage_of_name == Entity::Linkage::Internal ||
                   unit_local(named);
        }
    case TemplateArgument::KindT::TemplateName: {
        if (a.template_entity)
            return false;
        const Optional<sema::Declared> named = declared_in_field(a.value);
        /* (T::template TT, dependent: no entity is named until the
           specialization) */
        if (!named)
            return false;
        return named.value().entity().linkage_of_name ==
                   Entity::Linkage::Internal ||
               unit_local(named.value());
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
bool SemanticAnalysis::unit_local(sema::Declared e) const
{
    UnitLocalQuery query(*this);
    uint32_t i = e.index().index();
    while (unit_local_memo.size() <= i)
        unit_local_memo.append(0);
    if (unit_local_memo[i])
        return unit_local_memo[i] == 2;
    /* (no, while the question is asked: a type may lead back to e) */
    unit_local_memo[i] = 1;
    bool local = unit_local_uncached(e);
    if (local)
        unit_local_memo[i] = 2;
    unit_local_touched.append(e);
    return local;
}

uint8_t SemanticAnalysis::default_argument_closure_context(
    Optional<sema::Function> function) const
{
    if (!function || !function->entity().instantiation)
        return 0;
    Optional<sema::Declared> pattern = specialized_template(index_of(function));
    if (!pattern)
        return 0;
    Optional<sema::Scope> owner =
        optional_scope(pattern.value().entity().enclosing);
    if (!owner || owner.value().entity().kind != Entity::Kind::ClassType ||
        owner.value().entity().instantiation)
        return 0;
    SyntaxRef definition = template_definition(pattern.value());
    if (!definition)
        return 0;
    for (DeclarationIndex d = owner.value().entity().first_declaration; d;
         d = declared_of(index_of(owner)).next_declaration(d)) {
        SyntaxRef inside = declared_of(index_of(owner)).declaration_node(d);
        if (inside.first_token() <= definition.first_token() &&
            definition.end_token() <= inside.end_token())
            return 0;
    }
    if (pattern.value().entity().inline_ &&
        !pattern.value().entity().inline_for_linkage)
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

/* [impl.clang] a member function or static data member whose type, as it is
   written, names a type of this translation unit is the unit's own, as a
   namespace's is (declare_new_entity).  (A deduced return type is not
   written: [dcl.spec.auto]/3.) */
bool SemanticAnalysis::member_type_unit_local(const Entity &x) const
{
    if (x.kind != Entity::Kind::Function &&
        (x.kind != Entity::Kind::Variable || x.nonstatic_member))
        return false;
    if (x.enclosing.is_global() ||
        declared_of(x.enclosing).entity().kind != Entity::Kind::ClassType)
        return false;
    if (!x.placeholder_return)
        return type_without_external_linkage(x.type, true, true);
    bool local = false;
    for (QualifiedType parameter : type_table.parameters(x.type.unqualified()))
        local = local || type_without_external_linkage(parameter, true, true);
    return local;
}

bool SemanticAnalysis::unit_local_uncached(sema::Declared e) const
{
    for (Optional<sema::Declared> k = e; k;
         k = declared_or_none(k.value().entity().enclosing)) {
        const sema::Declared x_handle = k.value();
        const Entity &x = x_handle.entity();
        /* [abi:closure-types]: a closure type of a variable's initializer is
           the variable's: no other unit names it when none names that */
        const EntityIndex variable = x.details().closure_variable;
        if (x.kind == Entity::Kind::ClassType && variable) {
            /* (a specialization's linkage is its own: a static partial
               specialization's template need not be static) */
            const sema::Declared owner = declared_of(variable);
            if (owner.entity().linkage_of_name == Entity::Linkage::Internal ||
                unit_local(owner))
                return true;
        } else if (x.kind == Entity::Kind::ClassType) {
            bool namespace_scope = x.enclosing.is_global() ||
                                   declared_of(x.enclosing).entity().kind ==
                                       Entity::Kind::NamespaceEntity;
            if (x.details().lambda && namespace_scope)
                return true;
            /* a local class or closure type of a function that no other
               translation unit defines too */
            if (x_handle.enclosing_function() &&
                !x_handle.visible_local_class())
                return true;
        }
        /* (a specialization of a static function template is internal as
           its template is; its own linkage may be its arguments') */
        if (x.kind == Entity::Kind::Function && !(x_handle == e)) {
            sema::Declared declared = x_handle;
            if (x.instantiation)
                declared = specialized_template(x_handle.index()).value();
            if (declared.entity().linkage_of_name == Entity::Linkage::Internal)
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
    /* (last: a closure in a variable's initializer may be the variable's
       type, and asks about the variable again; what else there is to say
       of the variable is known by then) */
    for (Optional<sema::Declared> k = e; k;
         k = declared_or_none(k.value().entity().enclosing))
        if (member_type_unit_local(k.value().entity()))
            return true;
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
        const sema::Declared x_handle = declared_of(record.entity);
        const Entity &x = x_handle.entity();
        if (x.kind != Entity::Kind::ClassType &&
            x.kind != Entity::Kind::Enumeration)
            return false;
        if (visible && x.linkage_of_name == Entity::Linkage::None &&
            declared_of(record.entity).visible_local_class() &&
            !unit_local(declared_of(record.entity)))
            return false;
        /* (also a member class of a unit's own specialization, and a
           closure type of namespace scope) */
        if (arguments && unit_local(declared_of(record.entity)))
            return true;
        if (x.linkage_of_name != Entity::Linkage::External)
            return true;
        /* [basic.link]/4: an unnamed enumeration of namespace scope with
           no typedef name for linkage purposes has no name another
           translation unit could write (for a template argument) */
        if (arguments && !x.name && !x.details().linkage_name &&
            !x.details().lambda &&
            (x.enclosing.is_global() ||
             declared_of(x.enclosing).entity().kind ==
                 Entity::Kind::NamespaceEntity))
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
        return type_without_external_linkage(
                   declared_of(record.entity).entity().type, visible,
                   arguments) ||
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
bool SemanticAnalysis::const_default_constructible(sema::Class c) const
{
    const Entity &x = c.entity();
    for (sema::Function k : constructors_of(x))
        if (!k.entity().implicit && signature(k).parameter_count() ==
                                        k.entity().details().default_arguments)
            return true;
    /* a constructor template callable without arguments, its parameters
       a pack or defaulted, is user-provided too */
    const RecordChains &held = held_templates();
    for (uint32_t t = held.first(x.details().constructor_templates);
         x.details().constructor_templates && t; t = held.after(t)) {
        const FunctionTemplate &f =
            function_templates[TemplateRef::from_number(t)];
        QualifiedType of = declared_of(f.entity).entity().type;
        uint32_t required = type_table[of.unqualified()].parameter_count;
        if (required &&
            type_table[type_table.parameters(of.unqualified())[required - 1]
                           .unqualified()]
                    .kind == Type::Kind::PackExpansion)
            required--;
        if (required <= f.default_arguments)
            return true;
    }
    if (c.is_union() && x.member_count)
        return false;
    for (sema::Field member : c.members()) {
        const Entity &m = member.entity();
        /* an unnamed bit-field is not a member ([class.bit]/2) */
        if (m.bit_field && !m.name)
            continue;
        /* (7.4): "each direct non-variant non-static data member
           M of T has a default member initializer or ..." */
        if (m.details().default_initializer && !c.is_union())
            continue;
        const struct Type &own = type_table[m.type.unqualified()];
        if (!c.is_union() && own.kind == Type::Kind::ClassType &&
            declared_of(own.entity).entity().details().anonymous_object ==
                member &&
            declared_of(own.entity).entity().union_) {
            /* (7.6): an anonymous union member has an initialized member */
            if (variant_initialized(member))
                continue;
            return false;
        }
        QualifiedType t = m.type;
        t = element_type(t);
        if (type_table[t.unqualified()].kind != Type::Kind::ClassType ||
            !const_default_constructible(class_of(t)))
            return false;
    }
    for (sema::Base base : c.bases()) {
        if (!const_default_constructible(base.cls()))
            return false;
    }
    return true;
}

/* the rules of declare that only a variable's declaration meets: whether
   it defines the variable (definition is set then), and what its type and
   initializer must satisfy */
AnalysisResult SemanticAnalysis::declare_variable_rules(
    SyntaxRef declaration, TokenIndex id, Entity::Kind kind, QualifiedType type,
    const Specified &s, bool &definition, bool initialized, uint32_t name,
    bool qualified, bool block, const struct Type &record, bool is_reference)
{
    /* [basic.def]/2: a declaration is a definition unless "it
       contains the extern specifier ... and neither an initializer nor
       a function-body" */
    definition = !s.extern_ || initialized;
    /* [ext:microsoft_declspec] dllimport (ignored on clang's target)
       still makes a declaration without an initializer a
       non-definition */
    if ((s.gnu_flags | declarator_flags).has(GnuFlag::Dllimport) &&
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
        return ill_formed_at_token(id, "a variable shall not have type void",
                                   "basic.types");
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
        require_complete(declared_or_none(record.entity));
        if (definition && !declared_of(record.entity).entity().details().size &&
            declared_of(record.entity).entity().instantiation &&
            !declared_of(record.entity).entity().defined) {
            /* [temp.inst]/2: a class template specialization named before
               its template was defined (e.g. through a typedef) is
               implicitly instantiated when an object of it is defined */
            uint32_t k =
                declared_of(record.entity).entity().instantiation.index();
            TemplateRef ct = instantiations.at_index(k)
                                 .template_entity.value()
                                 .entity()
                                 .template_record;
            if (ct && !instantiations.at_index(k).defining) {
                Optional<sema::Declared> done = declared_or_none(record.entity);
                /* (a copy: instantiate_class may grow template_arguments) */
                OwnedArray<TemplateArgument> arguments;
                for (uint32_t i = 0;
                     i < instantiations.at_index(k).argument_count; i++)
                    arguments.append(
                        template_arguments
                            [instantiations.at_index(k).first_argument + i]);
                VTRY(ir, instantiate_class(
                             declaration, ct, arguments.data(),
                             instantiations.at_index(k).argument_count, done));
            }
        }
        const sema::Declared c_handle = declared_of(record.entity);
        const Entity &c = c_handle.entity();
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
            for (sema::Class m : ill_formed_member_classes)
                if (m == record.entity)
                    member_ill_formed = true;
            if (member_ill_formed)
                return ill_formed(declaration,
                                  "the member class of a class template "
                                  "specialization this declaration needs "
                                  "is ill-formed",
                                  "temp.inst");
            AnalysisResult refused = not_supported(declaration, "class.pre");
            if (c.instantiation && instantiations[c.instantiation].has_failure)
                instantiation_detail(instantiations[c.instantiation].failure);
            return refused;
        }
        /* [basic.def]/5 */
        if (definition && !declared_of(record.entity).entity().details().size)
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
    element = element_type(element);
    if (type_table[element.unqualified()].kind == Type::Kind::ClassType)
        user_default = const_default_constructible(class_of(element));
    if (definition && !initialized && !user_default &&
        cv_of(type_table, type).has(cv_const))
        return ill_formed_at_token(id,
                                   "the default-initialization of an "
                                   "object of a const-qualified type "
                                   "needs a const-default-constructible "
                                   "class type",
                                   "dcl.init");
    return AnalysisResult::WellFormed;
}

/* declare's new entity: its linkage as implied (unnamed types and types
   with no external linkage make it internal), its place among the
   overloads of its name, and the name bound to it */
void SemanticAnalysis::declare_new_entity(
    SyntaxRef declaration, Entity::Kind kind, QualifiedType type,
    const ExceptionSpecification &exceptions, bool definition, uint32_t name,
    sema::Scope scope, Entity::Linkage implied, bool const_object,
    Optional<sema::Declared> overloads, Optional<sema::Declared> held_name,
    Optional<sema::Declared> using_tail, Optional<sema::Declared> hides,
    Optional<sema::Declared> &declared_entity)
{
    if (const_object)
        implied = Entity::Linkage::Internal;
    /* [basic.link]/4.3: an unnamed class without a typedef name for
       linkage purposes ([dcl.typedef]/9) has no name for linkage; a
       variable of its type is [basic.link]/8's "entity with no
       linkage" type's, which [impl.clang] clang gives internal linkage */
    bool unnamed_type = false;
    if (kind == Entity::Kind::Variable &&
        implied == Entity::Linkage::External && unnamed_class_object(type) &&
        type_without_external_linkage(type, true)) {
        implied = Entity::Linkage::Internal;
        unnamed_type = true;
    }
    /* [impl.clang] a function or variable whose type is made of a
       class or enumeration of an unnamed namespace cannot be named in
       another translation unit: its symbol is local; one of a local class
       or closure type of an inline function can (VisibleNoLinkage) */
    if ((kind == Entity::Kind::Variable || kind == Entity::Kind::Function) &&
        implied == Entity::Linkage::External && !c_language &&
        type_without_external_linkage(type, true, true)) {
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
    for (sema::Declared o : overloads_of(overloads))
        if (declared_of(o).entity().named_by_using)
            shared = true;
    const sema::DeclaredDeclaration made =
        new_entity(kind, name, scope_at(scope));
    made.declare_hidden_type(index_of(hides));
    made.declare_unnamed_type_linkage(unnamed_type);
    made.declare_type(type);
    made.declare_linkage(implied);
    if (definition)
        made.define();
    if (kind == Entity::Kind::Function)
        made.declare_exceptions(exceptions);
    made.add_declaration(declaration);
    if (overloads && shared) {
        made.declare_next_overload(index_of(overloads));
        made.declare_hidden_type(
            overloads.value().entity().details().hidden_type);
        made.bind_in(scope_at(scope));
    } else if (overloads) {
        /* another function of the set: last in its chain, the name
           still bound to the first */
        sema::Function last =
            last_overload(function_or_none(index_of(overloads)));
        declaration_of(sema::Declared(last)).declare_next_overload(made);
        made.declare_hidden_type(
            overloads.value().entity().details().hidden_type);
    } else if (held_name) {
        TemplateNameFunction x;
        x.name = index_of(held_name);
        x.function = function_of(made);
        template_name_functions.append(x);
    } else {
        if (using_tail)
            made.declare_next_overload(index_of(using_tail));
        made.bind_in(scope_at(scope));
    }
    declared_entity = made;
}

/* declare of a name that is declared in its scope already: this declaration
   must redeclare the same entity, and then adds to it (its definition, a
   bound the type gives an array) */
AnalysisResult SemanticAnalysis::declare_redeclaration(
    SyntaxRef declaration, TokenIndex id, Entity::Kind kind,
    QualifiedType &type, const Specified &s,
    const ExceptionSpecification &exceptions, bool definition,
    sema::Declared prior, Optional<sema::Declared> overloads,
    Entity::Linkage implied, bool in_unnamed,
    Optional<sema::Declared> &declared_entity)
{
    const Entity &e = prior.entity();
    VTRY(same_entity, redeclares(declaration, id, prior, kind, type, exceptions,
                                 s.constexpr_));
    /* [basic.def.odr]/1: "No translation unit shall contain more than
       one definition of any variable, function" ([ext.clang] a
       function's versions, target_version, each defined once) */
    /* ([impl.clang] a function's second definition: an error, the
       function still the one the first declared, its other overloads
       unaffected) */
    bool redefinition =
        definition && e.defined &&
        !(kind == Entity::Kind::Function &&
          another_function_version(function_of(prior), declaration));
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
    if (kind == Entity::Kind::Function && e.kind == Entity::Kind::Function) {
        /* [dcl.fct.default]/4: a friend declaration that specifies a
           default argument is the function's only declaration */
        for (sema::Function f : friend_default_functions)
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
    const bool after_definition = prior.entity().defined;
    if (definition)
        declaration_of(prior).define();
    /* the bound a later declaration gives an array */
    if (type_table[type.unqualified()].kind == Type::Kind::Array &&
        type_table[type.unqualified()].bound_known)
        declaration_of(prior).declare_type(type);
    declaration_of(prior).add_declaration(declaration, after_definition);
    declared_entity = prior;
    return AnalysisResult::WellFormed;
}

/* declare's lookup of the entity this declaration declares again: where a
   qualified declarator-id names it, or among the names bound in the
   current scope (and, for C language linkage, the global one).  scope is
   the scope that declares the name, prior the earlier declaration found. */
AnalysisResult SemanticAnalysis::find_prior_declaration(
    SyntaxRef declaration, TokenIndex id, Entity::Kind kind, QualifiedType type,
    const Specified &s, bool definition, uint32_t name, bool qualified,
    sema::Scope &scope, Optional<sema::Declared> &prior)
{
    if (qualified) {
        /* a typedef-name is no member a qualified declarator-id declares
           again ([dcl.meaning]/1 has a function or variable in mind):
           clang's error [impl.clang], by a rule C++20 does not word */
        if (kind == Entity::Kind::TypedefName)
            return ill_formed_at_token(id,
                                       "a typedef declarator cannot be "
                                       "qualified",
                                       "dcl.meaning");
        scope = scope_at(index_of(qualified_scope));
        /* [namespace.memdef]/2: "Members of a named namespace can also be
           defined outside that namespace by explicit qualification of the
           name being defined, provided that the entity being defined was
           already declared in the namespace and the definition appears
           after the point of declaration in a namespace that encloses the
           declaration's namespace." */
        if (!current_scope.encloses(scope))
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
        Optional<sema::Function> beside_template;
        auto holder = scope_at(scope).bound(name);
        if (kind == Entity::Kind::Function && holder &&
            holder.value().entity().kind == Entity::Kind::None &&
            holder.value().entity().held_by_template) {
            beside_template =
                function_beside_template(holder.value(), type, scope);
            if (!beside_template &&
                function_beside_template(holder.value(), type))
                return ill_formed_at_token(
                    id,
                    "the member a qualified declarator-id declares again "
                    "shall not merely have been introduced by a "
                    "using-declaration",
                    "dcl.meaning");
        }
        LookupResult found;
        if (!beside_template)
            found = lookup_in_namespace(scope, name, LookupFilter::Any);
        if (beside_template) {
            prior = as_declared(beside_template);
        } else if (found.ambiguous || found.unknown || !found.entity) {
            /* [dcl.meaning]/1: no member of the name at all (none a friend
               or block-scope declaration declared either, which lookup
               does not find, [namespace.memdef]/3) is no previously
               declared member */
            bool unbound = false;
            Optional<sema::Declared> friend_declared;
            Optional<sema::Declared> block_function;
            for (sema::Declared e : block_declared)
                if (declared_of(e).entity().enclosing == scope &&
                    declared_of(e).entity().name == name) {
                    unbound = true;
                    if (kind == Entity::Kind::Function &&
                        same_signature(function_of(e), type)) {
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
                block_function.value().entity().c_language_linkage ==
                    c_language)
                friend_declared = block_function;
            /* [namespace.memdef]/3 and [dcl.meaning]/1 (CWG 1477): a
               function a friend declaration made a member of the namespace
               is nominable there: this declaration is of it, and binds its
               name */
            if (friend_declared && !found.ambiguous && !found.unknown) {
                prior = friend_declared;
                declaration_of(prior.value()).bind_in(scope_at(scope));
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
            sema::Scope in = scope_at(prior.value().entity().enclosing);
            if (scope_at(found.found_in).bound(name) != prior ||
                found.found_in != in)
                /* named by a using-declaration there, or found through a
               using-directive */
                return not_supported_because(
                    declaration, "dcl.meaning",
                    "a qualified redeclaration through a "
                    "using declaration or directive");
            for (sema::Scope y = in; y != scope; y = y.parent())
                if (y.is_global() || !y.entity().inline_)
                    return ill_formed_at_token(
                        id,
                        "the nested-name-specifier of a declarator-id shall "
                        "nominate the namespace the declared name is a "
                        "member of (not one of a nested namespace)",
                        "dcl.meaning");
            scope = in;
        }
    } else {
        prior = scope_at(scope).bound(name);
        /* [basic.link]/7: a member of the namespace declared in a block before,
           whose name was not bound: this declaration is of that entity, and
           binds the name */
        if (!prior && is_namespace(declared_or_none(scope)) &&
            (kind == Entity::Kind::Function || kind == Entity::Kind::Variable))
            for (sema::Declared e : block_declared)
                if (declared_of(e).entity().enclosing == scope &&
                    declared_of(e).entity().name == name &&
                    (kind != Entity::Kind::Function ||
                     declared_of(e).entity().kind != Entity::Kind::Function ||
                     same_signature(function_of(e), type))) {
                    /* [dcl.array]/8: a bound given in the block is not
                       this scope's: the entity has this declaration's type
                       (a definition's initializer then completes it) */
                    if (!(declared_of(e).entity().type == type) &&
                        differ_in_major_bound(
                            type_table, declared_of(e).entity().type, type))
                        declaration_of(declared_of(e)).declare_type(type);
                    prior = declared_or_none(e);
                    declaration_of(declared_of(e)).bind_in(scope_at(scope));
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
        if (c_language && !scope.is_global() &&
            is_namespace(declared_or_none(scope)) &&
            (kind == Entity::Kind::Function || kind == Entity::Kind::Variable))
            if (Optional<sema::Declared> g = global_scope().bound(name))
                if (g.value().entity().kind == Entity::Kind::Variable &&
                    !(kind == Entity::Kind::Variable &&
                      g.value().entity().c_language_linkage))
                    return ill_formed_at_token(
                        id,
                        "an entity with C language linkage shall not be "
                        "declared with the same name as a variable in "
                        "global scope",
                        "dcl.link");
        if (!prior && c_language && is_namespace(declared_or_none(scope)) &&
            (kind == Entity::Kind::Function || kind == Entity::Kind::Variable))
            if (const Optional<sema::Declared> e =
                    c_linkage_entity(name, kind)) {
                const sema::Declared x_handle = e.value();
                const Entity &x = x_handle.entity();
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
                declaration_of(x_handle).bind_in(scope_at(scope));
            }
    }
    /* [dcl.typedef]/3: "In a given non-class scope, a typedef specifier
       can be used to redeclare the name of any type declared in that scope
       to refer to the type to which it already refers": typedef struct s
       { ... } s; the name still finds the class or enumeration */
    return AnalysisResult::WellFormed;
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
AnalysisResult SemanticAnalysis::declare(
    SyntaxRef declaration, TokenIndex id, Entity::Kind kind, QualifiedType type,
    const Specified &s, ExceptionSpecification exceptions, bool definition,
    bool initialized, Optional<sema::Declared> &declared_entity)
{
    declared_entity = {};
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
    sema::Scope scope = current_scope;
    Optional<sema::Declared> prior;
    bool qualified = qualified_declarator;
    VTRY(found_prior,
         find_prior_declaration(declaration, id, kind, type, s, definition,
                                name, qualified, scope, prior));
    if (prior && kind == Entity::Kind::TypedefName &&
        (prior.value().entity().kind == Entity::Kind::ClassType ||
         prior.value().entity().kind == Entity::Kind::Enumeration) &&
        type == prior.value().entity().type) {
        declared_entity = prior;
        return AnalysisResult::WellFormed;
    }
    /* [impl.clang] [dcl.typedef]/3 for a typedef-name a using-declaration
       brought into the scope: the same type is a redeclaration (the UCRT's
       using ::std::nullptr_t, then libc++'s typedef decltype(nullptr)
       nullptr_t) */
    if (prior && kind == Entity::Kind::TypedefName &&
        prior.value().entity().kind == Entity::Kind::TypedefName &&
        prior.value().entity().enclosing != scope &&
        type == prior.value().entity().type) {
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
    Optional<sema::Declared> using_tail;
    bool joined_using_set =
        prior && !qualified && scope_at(scope).bound_by_using(name);
    if (joined_using_set) {
        if (c_language && is_namespace(declared_or_none(scope)) &&
            kind == Entity::Kind::Function &&
            prior.value().entity().kind == Entity::Kind::None &&
            prior.value().entity().held_by_template &&
            function_template_of(prior)) {
            if (const Optional<sema::Declared> e =
                    c_linkage_entity(name, kind)) {
                const sema::Declared x_handle = e.value();
                const Entity &x = x_handle.entity();
                bool library = x.gnu_flags.has(GnuFlag::LibraryFunction);
                if (x.type == type ||
                    (library && differ_in_exceptions(x.type, type))) {
                    bool present = false;
                    for (const TemplateNameFunction &f :
                         template_name_functions)
                        if (f.name == index_of(prior) &&
                            f.function == function_of(x_handle)) {
                            present = true;
                            break;
                        }
                    if (!present)
                        template_name_functions.append(
                            {.name = index_of(prior),
                             .function = function_of(x_handle)});
                    declaration_of(x_handle).add_declaration(declaration);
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
        Entity::Kind prior_kind = prior.value().entity().kind;
        bool conflicting = ((prior_kind == Entity::Kind::Enumerator ||
                             prior_kind == Entity::Kind::Variable) &&
                            (kind == Entity::Kind::Variable ||
                             kind == Entity::Kind::Function)) ||
                           (prior_kind == Entity::Kind::Function &&
                            kind == Entity::Kind::Variable);
        if (conflicting && (prior_kind == Entity::Kind::Enumerator ||
                            prior.value().entity().enclosing != scope))
            return ill_formed_at_token(id,
                                       "a declaration conflicts with the "
                                       "target of a using-declaration in its "
                                       "scope",
                                       "basic.scope.declarative");
        if (AnalysisResult conflict =
                using_function_conflict(id, prior.value(), scope, kind, type);
            conflict != AnalysisResult::WellFormed)
            return conflict;
        bool join = kind == Entity::Kind::Function &&
                    is_namespace(declared_or_none(scope)) &&
                    prior.value().entity().kind == Entity::Kind::None &&
                    prior.value().entity().held_by_template &&
                    function_template_of(prior);
        if (join) {
            const RecordChains &chains = held_templates();
            for (uint32_t i = chains.first(index_of(prior)); i;
                 i = chains.after(i))
                if (function_templates[TemplateRef::from_number(i)].name ==
                        index_of(prior) &&
                    function_templates[TemplateRef::from_number(i)].unusable)
                    join = false;
        }
        if (join)
            for (const TemplateNameFunction &x : template_name_functions)
                /* (a function of this scope itself, declared before the
                   using-declaration, is redeclared, not conflicted with) */
                if (x.name == index_of(prior) &&
                    x.function.entity().enclosing != scope &&
                    same_signature(x.function, type))
                    join = false;
        /* [namespace.udecl]/1, [over.load]/1: a function of other parameters
           beside the functions a using-declaration introduced into the
           namespace is another overload of the name here: the first of
           the scope's chain, the introduced ones after it (as
           void f(int); using M::f; makes it) */
        /* (a block's function declaration redeclaring the function its
           using-declaration introduced: declare_in_block_with_linkage) */
        if (!join && kind == Entity::Kind::Function &&
            !scope.namespace_scope() &&
            scope.entity().kind != Entity::Kind::ClassType && !qualified &&
            prior.value().entity().kind == Entity::Kind::Function &&
            is_namespace(declared_or_none(prior.value().entity().enclosing)) &&
            same_signature(function_of(prior.value()), type))
            prior = {};
        else if (!join && kind == Entity::Kind::Function &&
                 is_namespace(declared_or_none(scope)) && !c_language &&
                 !qualified &&
                 prior.value().entity().kind == Entity::Kind::Function &&
                 prior.value().entity().enclosing != scope) {
            using_tail = prior;
            prior = {};
        } else if (!join) {
            return not_supported_because(
                declaration, "namespace.udecl",
                "a declaration conflicting with a name introduced elsewhere");
        }
    }
    if (prior && joined_using_set) {
        if (prior.value().entity().enclosing != scope) {
            const sema::DeclaredDeclaration held_entity =
                new_entity(Entity::Kind::None, name, scope_at(scope));
            held_entity.declare_held_by_template();
            for (size_t i = 0, k = function_templates.size(); i < k; i++)
                if (function_templates.at_index(i).name == index_of(prior)) {
                    FunctionTemplate copy = function_templates.at_index(i);
                    copy.name = held_entity;
                    new_template(copy);
                }
            for (size_t i = 0, k = template_name_functions.size(); i < k; i++)
                if (template_name_functions[i].name == index_of(prior))
                    template_name_functions.append(
                        {.name = held_entity,
                         .function = template_name_functions[i].function});
            held_entity.bind_in(scope_at(scope));
            prior = held_entity;
        }
        joined_set = true;
    }
    /* [basic.scope.hiding]/2: "If a class name or enumeration name and a
       variable, data member, function, or enumerator are declared in the same
       declarative region (in any order) with the same name ..., the class or
       enumeration name is hidden wherever the variable, data member, function,
       or enumerator name is visible." */
    Optional<sema::Declared> hides;
    if (prior && prior->names_class_or_enumeration()) {
        /* [dcl.typedef]/6: a typedef-name declared again "to refer to the
           type to which it already refers" only; a class or enumeration
           of that name in the scope, and a typedef of a fundamental type,
           conflict ([basic.scope.declarative]/4) */
        if (kind == Entity::Kind::TypedefName && !qualified &&
            prior.value().entity().enclosing == scope &&
            type_table[type.unqualified()].kind == Type::Kind::Fundamental)
            return ill_formed_at_token(
                id,
                "a typedef-name can be redeclared only to refer to the type "
                "to which it already refers",
                "dcl.typedef");
        if (kind == Entity::Kind::TypedefName || qualified ||
            prior.value().entity().enclosing != scope)
            /* a typedef-name for another type: [dcl.typedef]/6 */
            return not_supported_because(
                declaration, "basic.scope.hiding",
                "a declaration hiding a class or enum name in this way");
        hides = prior;
        prior = {};
    }
    declaration_hides = hides;
    bool block = !scope.namespace_scope();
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
                                                 exceptions, initialized,
                                                 declared_entity);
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
        prior.value().entity().kind == kind &&
        type_table[type.unqualified()].kind == Type::Kind::Array &&
        !type_table[type.unqualified()].bound_known &&
        differ_in_major_bound(type_table, prior.value().entity().type, type))
        type = prior.value().entity().type;
    const struct Type record = type_table[type.unqualified()];
    bool is_reference = record.kind == Type::Kind::LvalueReference ||
                        record.kind == Type::Kind::RvalueReference;
    if (kind == Entity::Kind::Variable) {
        VTRY(r, declare_variable_rules(declaration, id, kind, type, s,
                                       definition, initialized, name, qualified,
                                       block, record, is_reference));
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
        const sema::Declared c_handle = declared_of(record.entity);
        const Entity &c = c_handle.entity();
        if (!c.name && !c.details().linkage_name) {
            const sema::DeclaredDeclaration named =
                declaration_of(declared_of(record.entity));
            named.declare_linkage_name(name);
            named.declare_linkage(Entity::Linkage::External);
            /* (and its unnamed member classes have it now,
               class_specifier) */
            for (sema::Declared m_handle : declared_after(c_handle)) {
                const Entity &m = m_handle.entity();
                if (m.kind == Entity::Kind::ClassType && !m.name &&
                    !m.details().linkage_name && !m.details().lambda &&
                    !m.enclosing.is_global() &&
                    declared_of(m.enclosing).entity().kind ==
                        Entity::Kind::ClassType &&
                    declared_of(m.enclosing).entity().linkage_of_name ==
                        Entity::Linkage::External)
                    declaration_of(m_handle).declare_linkage(
                        Entity::Linkage::External);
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
    else if (s.static_ ||
             ((s.gnu_flags | declarator_flags).has(GnuFlag::InternalLinkage) &&
              !block))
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
    bool in_unnamed = scope.within_unnamed_namespace();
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
    Optional<sema::Declared> overloads;
    /* [basic.scope.declarative]/4, [temp.over]/1: a function declared after a
       function template of the name in the same scope: the name is held by
       the template (function_template_definition), the function one of the
       non-template functions a call of it weighs (template_name_functions);
       a declaration of one of them with the same parameters redeclares it */
    Optional<sema::Declared> held_name;
    if (prior && kind == Entity::Kind::Function && !qualified &&
        prior.value().entity().kind == Entity::Kind::None &&
        prior.value().entity().held_by_template &&
        prior.value().entity().enclosing == scope &&
        (!c_language || joined_set)) {
        /* (only while a usable template holds it) */
        bool usable = false;
        const RecordChains &chains = held_templates();
        for (uint32_t i = chains.first(index_of(prior)); i; i = chains.after(i))
            if (!function_templates[TemplateRef::from_number(i)].unusable)
                usable = true;
        if (!usable)
            return not_supported_because(
                declaration, "basic.scope.declarative",
                "a function beside an unusable function template of its name");
        held_name = prior;
        Optional<sema::Function> beside =
            function_beside_template(held_name.value(), type);
        prior = {};
        if (beside)
            prior = beside.value();
        if (!prior && !qualified) {
            /* [namespace.memdef]/3: a function a friend declaration
               declared first, its name not bound: it is now one of the
               non-template functions of the name */
            Optional<sema::Function> unbound =
                declared_unbound(scope, name, type);
            if (unbound) {
                prior = unbound.value();
                TemplateNameFunction x;
                x.name = index_of(held_name);
                x.function = unbound.value();
                template_name_functions.append(x);
            }
        }
    }
    if (prior && kind == Entity::Kind::Function &&
        prior.value().entity().kind == Entity::Kind::Function) {
        const sema::Function prior_function = function_of(prior.value());
        /* [ext:gnu_attributes] [impl.clang] a function with clang's
           enable_if is another than one of the same parameters without */
        Optional<sema::Declared> same;
        for (sema::Declared o : overloads_of(prior))
            if (!same && same_signature(function_of(o), type) &&
                o.entity().gnu_flags.has(GnuFlag::EnableIf) ==
                    s.gnu_flags.has(GnuFlag::EnableIf))
                same = o;
        /* a function declared before by a friend declaration only
           ([namespace.memdef]/3), whose name is bound to others */
        if (!same && !qualified) {
            /* [namespace.memdef]/3, [class.friend]/6: the definition (or
               redeclaration) in the namespace is of the function the friend
               declaration declared there; it now joins the name's set */
            Optional<sema::Function> unbound =
                declared_unbound(scope, name, type);
            if (unbound) {
                const sema::Function u = unbound.value();
                if (prior.value().entity().named_by_using ||
                    u.entity().details().next_overload)
                    return not_supported_because(
                        declaration, "class.friend",
                        "a friend-declared function that cannot join the "
                        "overload set");
                sema::Function last = last_overload(prior_function);
                declaration_of(sema::Declared(last))
                    .declare_next_overload(u.index());
                declaration_of(sema::Declared(u))
                    .declare_hidden_type(
                        prior.value().entity().details().hidden_type);
                same = sema::Declared(u);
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
            for (sema::Declared o : overloads_of(prior))
                if (c_language && implied != Entity::Linkage::Internal &&
                    !in_unnamed && !s.gnu_flags.has(GnuFlag::Overloadable) &&
                    declared_of(o).entity().c_language_linkage &&
                    declared_of(o).entity().linkage_of_name !=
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
        VTRY(r,
             declare_redeclaration(declaration, id, kind, type, s, exceptions,
                                   definition, prior.value(), overloads,
                                   implied, in_unnamed, declared_entity));
    } else {
        declare_new_entity(declaration, kind, type, exceptions, definition,
                           name, scope, implied, const_object, overloads,
                           held_name, using_tail, hides, declared_entity);
    }
    /* [basic.def.odr]/11: "A definition of an inline function or variable
       shall be reachable from the end of every definition domain in which
       it is odr-used outside of a discarded statement."  So it is emitted
       where it is used; an entity is inline once a declaration says so */
    if (s.inline_)
        declaration_of(declared_entity.value()).declare_inline();
    /* [dcl.constexpr]/1: "A function or static data member declared with
       the constexpr or consteval specifier is implicitly an inline function
       or variable"; the rules on a definition's body are function_body's
       (function-definition.cpp) */
    if (s.constexpr_ &&
        declared_entity->entity().kind == Entity::Kind::Function) {
        declaration_of(declared_entity.value()).declare_inline();
        declaration_of(declared_entity.value()).declare_constexpr(s.consteval_);
    }
    /* a qualified name's claim would be looked up where the declaration
       is, not in its namespace */
    declare_name(declaration, declared_entity.value(), id, type,
                 declarations_claimable && !qualified);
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
SemanticAnalysis::compatible_exceptions(TokenIndex id, sema::Declared prior,
                                        ExceptionSpecification now)
{
    ExceptionSpecification before = prior.entity().exceptions;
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
    TokenIndex id, sema::Declared prior, sema::Scope scope, Entity::Kind kind,
    QualifiedType type)
{
    if (kind != Entity::Kind::Function || instantiating ||
        class_instantiating || instantiation_depth ||
        prior.entity().kind != Entity::Kind::Function)
        return AnalysisResult::WellFormed;
    /* ([basic.link]/6: a block's function declaration declares a function
       of the innermost enclosing namespace, the same function as that
       namespace's) */
    sema::Scope home = scope_at(scope);
    if (!is_namespace(declared_or_none(scope)) &&
        scope.entity().kind != Entity::Kind::ClassType)
        home = scope.innermost_namespace();
    OwnedArray<sema::Function> introduced;
    overload_set(function_or_none(prior), introduced);
    for (sema::Function f : introduced)
        if (f.entity().kind == Entity::Kind::Function &&
            f.entity().enclosing != home && same_signature(f, type))
            return ill_formed_at_token(
                id,
                "a function declaration with the same name and "
                "parameter-type-list as a function introduced by a "
                "using-declaration, which does not declare the same "
                "function, is ill-formed",
                "namespace.udecl");
    return AnalysisResult::WellFormed;
}

/*
 * [basic.scope.declarative]/4, [basic.link]/11: whether a declaration of
 * type, at id, may declare again the entity prior, which its name and, of a
 * function, its parameters found; type becomes the entity's where the
 * declarations may differ.
 */
AnalysisResult SemanticAnalysis::redeclares(
    SyntaxRef declaration, TokenIndex id, sema::Declared prior,
    Entity::Kind kind, QualifiedType &type,
    const ExceptionSpecification &exceptions, bool constexpr_specified)
{
    const Entity &e = prior.entity();
    /* declared by a declaration not analysed (hold_names): the
       detail names the reason, which --why follows to that declaration */
    /* [basic.scope.declarative]/4: a variable template's name (held)
       is no variable's or function's of the scope: clang's
       "redefinition as different kind of symbol" */
    if (e.kind == Entity::Kind::None && variable_template_of(prior) &&
        e.enclosing == current_scope && !current_scope.bound_by_using(e.name))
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
                 declared_of(was.entity).entity().kind !=
                     Entity::Kind::ClassType) ||
                (now.kind == Type::Kind::ClassType &&
                 declared_of(now.entity).entity().kind !=
                     Entity::Kind::ClassType))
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
               noexcept-specifier of a C library function, one a system
               header declares or a builtin, keeps the first one's */
            bool missing = type_table[e.type.unqualified()].non_throwing &&
                           !exceptions.written;
            if (missing) {
                bool library = e.details().gnu_builtin_row != 0;
                if (!library && e.first_declaration)
                    library = in_system_header(
                        tree[prior.declaration_node(e.first_declaration)]
                            .first_token);
                /* [ext:gnu_attributes] (nothrow says it too) */
                if ((!e.c_language_linkage || !library) &&
                    exceptions.allows !=
                        ExceptionSpecification::Allowance::None) {
                    VTRY(r, mismatched_exceptions(id));
                }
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
                if (!deduced && !same_exceptions(e.exceptions, exceptions)) {
                    VTRY(r, mismatched_exceptions(id));
                }
                /* the later declaration's, [impl.clang] as clang's */
                declaration_of(prior).declare_type(type);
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
        /* (e may be the frozen record: the type just declared is read through
           prior) */
        const QualifiedType prior_type = prior.entity().type;
        if (!(prior_type == type) &&
            e.details().declared_returns.unqualified() &&
            function_returning(prior_type, e.details().declared_returns) ==
                type)
            type = prior_type;
        /* [over.load]/2: "Function declarations that differ only in the
           return type, the exception specification, or both cannot be
           overloaded." */
        if (!(prior.entity().type == type))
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
    if (kind == Entity::Kind::Function)
        return constexpr_redeclaration(id, function_of(prior),
                                       constexpr_specified);
    return AnalysisResult::WellFormed;
}

/* [dcl.constexpr]/1: every redeclaration must repeat constexpr. */
AnalysisResult SemanticAnalysis::constexpr_redeclaration(TokenIndex id,
                                                         sema::Function prior,
                                                         bool specified)
{
    /* [dcl.fct.def.default]/3: a defaulted comparison is implicitly
       constexpr when it is constexpr-compatible: a redeclaration may leave
       constexpr out, and may say it only of one that is */
    if (prior.entity().constexpr_implicit && !specified)
        return AnalysisResult::WellFormed;
    if (prior.entity().constexpr_ != specified)
        return ill_formed_at_token(id,
                                   "all declarations of a constexpr function "
                                   "shall contain the constexpr specifier",
                                   "dcl.constexpr");
    return AnalysisResult::WellFormed;
}

/* the function of type's parameters among those first names and those only
   blocks or friends have declared, that is the namespace space's */
Optional<sema::Function>
SemanticAnalysis::linked_function(Optional<sema::Function> first,
                                  sema::Scope space, uint32_t name,
                                  QualifiedType type, bool enable_if) const
{
    OwnedArray<sema::Function> functions;
    if (first)
        overload_set(first, functions);
    for (sema::Function f : functions)
        if (f.entity().enclosing == space && same_signature(f, type) &&
            f.entity().gnu_flags.has(GnuFlag::EnableIf) == enable_if)
            return f;
    return declared_unbound(space, name, type);
}

/* declaration declares entity, named at id (0: no name to claim) */
void SemanticAnalysis::declare_name(SyntaxRef declaration,
                                    sema::Declared entity, TokenIndex id,
                                    QualifiedType type, bool claimable,
                                    SyntaxRef outermost)
{
    if (!outermost)
        outermost = current_declaration;
    declared_names.append({.declaration = declaration,
                           .outermost = outermost,
                           .entity = entity,
                           .id = id,
                           .kind = entity.entity().kind,
                           .type = type,
                           .claimable = claimable});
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
    const Specified &s, const ExceptionSpecification &exceptions,
    bool initialized, Optional<sema::Declared> &declared_entity)
{
    uint32_t name = tokens.identifier(id);
    sema::Scope block = current_scope;
    sema::Scope space = block.innermost_namespace();
    const bool enable_if =
        (s.gnu_flags | declarator_flags).has(GnuFlag::EnableIf);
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
            declared_of(record.entity).entity().kind != Entity::Kind::ClassType)
            return not_supported_because(
                declaration, "class.pre",
                "a block extern variable of an unanalysed class");
        if (record.kind == Type::Kind::Fundamental &&
            record.fundamental == FundamentalType::Void)
            return not_supported_because(
                declaration, "basic.types",
                "a block extern variable of type void");
    }
    Optional<sema::Declared> target;
    auto here = scope_at(block).bound(name);
    /* [namespace.udecl]/14's "declare the same function": the function of
       the innermost enclosing namespace that the block's using-declaration
       introduced, declared again with its parameters (cwg1's k: using
       cwg1::i; void i(int = 1);), is redeclared, as without the using */
    if (here && kind == Entity::Kind::Function &&
        scope_at(block).bound_by_using(name) &&
        here.value().entity().kind == Entity::Kind::Function &&
        here.value().entity().enclosing == space &&
        !here.value().entity().details().next_overload &&
        same_signature(function_of(here.value()), type)) {
        target = here;
    } else if (here) {
        const sema::Declared x_handle = here.value();
        const Entity &x = x_handle.entity();
        if (x.kind == Entity::Kind::None ||
            scope_at(block).bound_by_using(name))
            return not_supported_because(declaration, "basic.scope.declarative",
                                         "a block declaration over an "
                                         "unanalysed or using-declared name");
        /* a local entity of the block: [basic.scope.declarative]/4 */
        if (!is_namespace(declared_or_none(x.enclosing)))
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
        const Entity &x = visible.entity->entity();
        bool has_linkage = (x.kind == Entity::Kind::Function ||
                            x.kind == Entity::Kind::Variable) &&
                           is_namespace(declared_or_none(x.enclosing));
        if (has_linkage && x.enclosing == space) {
            /* found there, or through a block's declaration of it; not
               through a using-declaration or using-directive */
            if (scope_at(visible.found_in).bound_by_using(name) ||
                (is_namespace(declared_or_none(visible.found_in)) &&
                 visible.found_in != space))
                return not_supported_because(declaration, "basic.link",
                                             "a block extern found through a "
                                             "using declaration or directive");
            /* [over.dcl]/1 ff.: a function of another signature is another
               function of the name, an overload, which hides the outer
               scope's functions: [basic.scope.block]/2.  [basic.link]/6:
               one of the namespace's that the block's overloads hide is
               still what a declaration of its signature would redeclare */
            target = visible.entity;
            if (kind == Entity::Kind::Function) {
                target = as_declared(
                    linked_function(function_or_none(index_of(visible.entity)),
                                    space, name, type, enable_if));
                if (!target)
                    target = as_declared(linked_function(
                        function_or_none(index_of(scope_at(space).bound(name))),
                        space, name, type, enable_if));
            }
            overloading = !target;
        } else if (visible.found_in == space && has_linkage &&
                   x.enclosing != space && x.kind != kind &&
                   scope_at(space).bound_by_using(name)) {
            /* [basic.link]/6: an entity of another namespace that the
               namespace's using-declaration names is "declared outside the
               innermost enclosing namespace scope", ignored: of another
               kind it is no redeclaration either, and the block declares
               a new entity of the namespace */
            using_ignored = true;
        } else if ((!is_namespace(declared_or_none(visible.found_in)) &&
                    visible.found_in.entity().kind !=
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
        /* [basic.link]/7: or one that lookup did not find because the
           namespace declares it after the inline function whose body this
           is (libstdc++'s std::__terminate declaring std::terminate before
           <exception> does) */
        auto member = scope_at(space).bound(name);
        if (using_ignored)
            member = {};
        bool functions = kind == Entity::Kind::Function && member &&
                         member.value().entity().kind == Entity::Kind::Function;
        for (sema::Declared e : block_declared)
            if (declared_of(e).entity().enclosing == space &&
                declared_of(e).entity().name == name) {
                if (kind == Entity::Kind::Function &&
                    declared_of(e).entity().kind == Entity::Kind::Function)
                    functions = true;
                else
                    target = declared_or_none(e);
            }
        if (!target && functions) {
            /* (a function of another signature is an overload) */
            target =
                as_declared(linked_function(function_or_none(index_of(member)),
                                            space, name, type, enable_if));
            overloading = !target;
        }
        /* the variable the block declares is the namespace's, declared
           after the inline function (visible.declared_late) */
        if (!target && !overloading && member &&
            kind == Entity::Kind::Variable &&
            member.value().entity().kind == Entity::Kind::Variable &&
            member.value().entity().enclosing == space)
            target = member;
        if (!target && !overloading && member)
            /* hidden by an outer namespace's name found first? not so:
               lookup would have found it */
            return not_supported_because(declaration, "basic.link",
                                         "a block extern of a namespace member "
                                         "that lookup did not find");
    }
    /* [dcl.array]/8: "if there is a preceding declaration of the entity in
       the same scope in which the bound was specified, an omitted array
       bound is taken to be the same as in that earlier declaration": a
       bound this block's declaration gives or omits is the type the name
       has in this scope only (block_types) */
    bool rebound = false;
    if (target) {
        VTRY(same_entity, redeclares(declaration, id, target.value(), kind,
                                     type, exceptions, s.constexpr_));
        rebound = kind == Entity::Kind::Variable &&
                  target.value().entity().type != type;
    }
    if (!target) {
        const sema::DeclaredDeclaration made = new_entity(kind, name, space);
        target = made;
        made.declare_type(type);
        if (kind == Entity::Kind::Function && s.constexpr_) {
            made.declare_constexpr(false);
            made.declare_inline();
        }
        made.declare_linkage(Entity::Linkage::External);
        /* a function whose parameters name a template argument: a call of
           it is the specialization's, as a local variable of such a type */
        made.declare_argument_bound(kind == Entity::Kind::Function &&
                                    argument_named);
        /* [basic.link]/4: within an unnamed namespace, internal */
        if (space.within_unnamed_namespace())
            made.declare_linkage(Entity::Linkage::Internal);
        /* [dcl.link]/5 */
        if (c_language && !(kind == Entity::Kind::Function &&
                            s.gnu_flags.has(GnuFlag::Overloadable)))
            made.declare_c_language_linkage();
        block_declared.append(target.value());
    }
    if (s.inline_)
        return ill_formed_at_token(id,
                                   "the inline specifier shall not appear on "
                                   "a block scope declaration",
                                   "dcl.inline");
    if (rebound) {
        VTRY(r, block_array_type(id, block, variable_of(target.value()), type));
    }
    declaration_of(target.value()).add_declaration(declaration);
    if (kind == Entity::Kind::Function) {
        UsingHiddenType b;
        b.scope = block;
        b.name = name;
        block_function_scopes.append(b);
    }
    if (here && overloading) {
        /* another function of the name this block declared: it follows
           them in the block's overload set */
        sema::Function last = last_overload(function_or_none(index_of(here)));
        if (last != index_of(target))
            declaration_of(sema::Declared(last))
                .declare_next_overload(index_of(target));
    } else {
        declaration_of(target.value()).bind_in(block);
    }
    declared_entity = target;
    declare_name(declaration, target.value(), id, type, declarations_claimable);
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
                                                  sema::Scope block,
                                                  sema::Variable variable,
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
    if (!bounded && scope_at(block).bound(variable.entity().name) == variable)
        return AnalysisResult::WellFormed;
    block_types.append({.scope = block, .entity = variable, .type = type});
    return AnalysisResult::WellFormed;
}

QualifiedType SemanticAnalysis::block_type_of(sema::Variable variable) const
{
    QualifiedType type = variable.entity().type;
    if (block_types.empty())
        return type;
    for (sema::Scope s = current_scope;
         s != global_scope() && !is_namespace(declared_or_none(s));
         s = declaring_scope(s))
        for (const BlockType &b : block_types)
            if (b.scope == s.index() && b.entity == variable)
                return b.type;
    return type;
}

void SemanticAnalysis::no_claims_after_hiding(uint32_t name)
{
    /* (what is shadowed is no use of it: not asked whether it is visible) */
    LookupResult outer = unqualified_found(name, LookupFilter::Any);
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
AnalysisResult SemanticAnalysis::declare_local(
    SyntaxRef declaration, TokenIndex id, Entity::Kind kind, QualifiedType type,
    const Specified &s, Optional<sema::Declared> &declared_entity)
{
    uint32_t name = tokens.identifier(id);
    sema::Scope scope = current_scope;
    Optional<sema::Declared> prior = scope_at(scope).bound(name);
    /* the class or enumeration of the block the name hides (declare) */
    Optional<sema::Declared> hides = declaration_hides;
    if (hides)
        prior = {};
    if (prior) {
        const sema::Declared e_handle = prior.value();
        const Entity &e = e_handle.entity();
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
            declaration_of(prior.value()).add_declaration(declaration);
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
    Optional<sema::Declared> conflicts =
        declared_or_none(scope.entity().conflicts);
    if (conflicts) {
        auto other = scope_at(conflicts.value()).bound(name);
        /* [basic.scope.block]/2: "If a declaration that is not a name-independent declaration and that binds a
           name in the block scope S of a ... handler of a function-try-block potentially conflicts with a
           declaration whose target scope is the parent scope of S, the program is ill-formed": the
           outermost block of a handler whose scope conflicts with the parameters' */
        Optional<sema::Declared> outer =
            declared_or_none(conflicts.value().entity().conflicts);
        if (!other && outer && outer.value().entity().parameter_scope &&
            !conflicts.value().entity().parameter_scope) {
            other = scope_at(outer.value()).bound(name);
            if (other)
                conflicts = outer;
        }
        if (other && other.value().entity().kind == Entity::Kind::None)
            return not_supported_because(
                declaration, "basic.scope.block",
                "a local name conflicting with an unanalysed declaration");
        if (other && conflicts.value().entity().parameter_scope)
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
    const sema::DeclaredDeclaration made =
        new_entity(kind, name, scope_at(scope));
    made.declare_hidden_type(index_of(hides));
    made.declare_type(type);
    made.declare_argument_bound(argument_named && argument_bound_type(type));
    made.declare_linkage(Entity::Linkage::None);
    if (kind == Entity::Kind::Variable)
        made.define();
    /* [basic.stc.auto]/1: "Variables that belong to a block or parameter
       scope and are not explicitly declared static, thread_local, or
       extern have automatic storage duration." */
    made.declare_automatic(kind == Entity::Kind::Variable && !s.static_ &&
                           !s.c11_thread_local);
    made.add_declaration(declaration);
    made.bind_in(scope_at(scope));
    declared_entity = made;
    declare_name(declaration, made, id, type, declarations_claimable);
    return AnalysisResult::WellFormed;
}

sema::Scope
SemanticAnalysis::open_scope(Optional<sema::Declared> conflicts_declared,
                             bool parameters)
{
    const sema::ScopeDeclaration s = new_block_scope(current_scope);
    s.declare_block_scope(index_of(conflicts_declared), parameters);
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
        !current_scope.namespace_scope() ||
        !current_declaration.is(SyntaxKind::FunctionDefinition))
        return false;
    /* (every earlier declaration of its name a version's definition) */
    if (Optional<sema::Declared> prior =
            scope_at(current_scope).bound(tokens.identifier(id))) {
        const sema::Declared x_handle = prior.value();
        const Entity &x = x_handle.entity();
        if (x.kind != Entity::Kind::Function || x.c_language_linkage ||
            x.details().next_overload || !x.first_declaration)
            return false;
        for (DeclarationIndex d = x.first_declaration; d;) {
            SyntaxRef other = prior.value().declaration_node(d);
            OwnedBuffer theirs;
            if (!other.is(SyntaxKind::FunctionDefinition) ||
                !function_version(other, theirs))
                return false;
            if (d == x.last_declaration)
                break;
            d = prior.value().next_declaration(d);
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
bool SemanticAnalysis::another_function_version(sema::Function f,
                                                SyntaxRef declaration)
{
    OwnedBuffer mine;
    if (!function_version(declaration, mine))
        return false;
    const Entity &x = f.entity();
    for (DeclarationIndex d = x.first_declaration; d;) {
        SyntaxRef other = f.declaration_node(d);
        OwnedBuffer theirs;
        if (other.is(SyntaxKind::FunctionDefinition) &&
            (!function_version(other, theirs) ||
             (theirs.size() == mine.size() &&
              !memcmp(theirs.data(), mine.data(), mine.size()))))
            return false;
        if (d == x.last_declaration)
            break;
        d = f.next_declaration(d);
    }
    bool known = false;
    for (sema::Function g : multiversioned_functions)
        known = known || g == f;
    if (!known)
        multiversioned_functions.append(f);
    return true;
}

} // namespace cplusplus
