/*
 * member-access.cpp: [expr.ref] Class member access, E1.E2 and E1->E2
 * (doc/PLAN-sema.md): the object
 * expression, the member found in its class ([class.member.lookup], a
 * class without bases yet), and the type and value category of /6.2;
 * `this` ([expr.prim.this]) and the implicit (*this). of a member's name
 * in a member function ([class.mfct.non-static]/2).  Static members and
 * member types come with the rest of [class.static].
 */
module;

#include <stdint.h>

module cplusplus;

import :internal;
import :rules_expression;
import :rules_overload;
import :context;
import :rules_declaration;
import :rules_template;
import :rules_basic;
import :rules_class;
import :rules_initialization;
import :model;

extern "C++" {

namespace cplusplus::sema
{

bool names_reference(const Context &context, Expression object)
{
    if (object.kind() != ExpressionKind::Name ||
        context.has(LanguageFeature::UnknownReferencesInConstantExpressions))
        return false;
    auto variable = object.named().as_variable();
    return variable && variable->type().as_reference();
}

/* [impl.sema]: `name` was refused as a member of `c` or of a base */
static Optional<uint32_t> refused_member(const Context &context, Class c,
                                         Name name)
{
    Optional<uint32_t> refused = context.refused(c.members(), name);
    for (BaseClass base : c.bases())
        if (!refused)
            refused = refused_member(context, base.base, name);
    return refused;
}

/* [basic.lookup.classref]/4: what E1.B::x names by B, a name looked up in
   the class of E1 first, then where the expression is */
Analysed<Qualifier>
ExpressionRules::object_qualifier(NestedNameSpecifier written,
                                  Expression object)
{
    Type type = object.type();
    if (auto pointer = type.as_pointer())
        type = pointer->pointee();
    auto named = qualifier(context, written, false, none_value, type);
    if (!named)
        return named.failure();
    if (!named->dependent &&
        named->region->kind() != QualifiedRegion::Kind::Class &&
        named->region->kind() != QualifiedRegion::Kind::Enumeration)
        return context.not_yet(written, "class.qual",
                               "a member of this qualifier");
    return *named;
}

/* [expr.ref]/7.5: E1.E::e: the enumerator of an unscoped member
   enumeration is a member of its class ([class.mem]/4), the class that
   names it; of another enumeration it is none (clang's words) */
Analysed<Class> ExpressionRules::enumerator_class(Enumeration e,
                                                  QualifiedRegion region,
                                                  Expression object,
                                                  SyntaxElement id)
{
    Name name = context.name(id);
    auto owner = Declaration(e).scope().owner();
    if (!region.lookup(name))
        return not_found_in(context, id, region, "member");
    if (e.is_scoped() || !owner || !owner->as_class()) {
        Type type = object.type();
        if (auto pointer = type.as_pointer())
            type = pointer->pointee();
        return context.ill_formed(id, "class.qual",
                                  "'{}::{}' is not a member of class '{}'",
                                  Declaration(e), name, type.unqualified());
    }
    return *owner->as_class();
}

/* the pointer type a dependent `object` has whatever the template's
   arguments are: its own, or that of what a pointer to a pointer points to */
static Optional<Type> always_pointer(Expression object)
{
    Type type = object.type();
    if (object.kind() == ExpressionKind::Dependent &&
        object.dependent_form() == DependentForm::Subscript &&
        !object.operand(1).is_type_dependent())
        if (auto elements = object.operand(0).type().as_pointer())
            type = elements->pointee();
    if (object.kind() == ExpressionKind::Dependent &&
        object.dependent_form() == DependentForm::Indirection)
        if (auto pointer = object.operand(0).type().as_pointer())
            type = pointer->pointee();
    if (type.as_pointer())
        return type;
    return none_value;
}

/* the class `object`, dependent for its operand alone, is cast to, when that is
   no template's and in none */
static Optional<Class> cast_to_known_class(Expression object)
{
    if (object.kind() != ExpressionKind::Dependent ||
        object.dependent_form() != DependentForm::Cast)
        return none_value;
    Type type = object.type();
    if (auto reference = type.as_reference())
        type = reference->referred();
    auto c = type.as_class();
    if (!c || type.is_dependent() || c->is_pattern() ||
        Declaration(*c).scope().is_templated())
        return none_value;
    return c;
}

/* whether `d`, a class's member, is of the class alone: a static member or an
   enumerator */
static bool names_no_object(Declaration d)
{
    if (auto f = d.as_function())
        return !f->object_class();
    return d.as_variable() || d.as_enumerator();
}

/* whether `object` names a structured binding of an initializer whose type is
   known in the template's definition, though the binding waits for the
   instantiation (StructuredBindingRules::bind) */
static bool names_known_binding(Expression object)
{
    if (object.kind() != ExpressionKind::Name)
        return false;
    auto variable = object.named().as_variable();
    if (!variable || !variable->binding() ||
        variable->binding()->kind() != ExpressionKind::Name)
        return false;
    auto bound = variable->binding()->named().as_variable();
    return bound && bound->initializer() &&
           !bound->initializer()->is_type_dependent() &&
           !bound->initializer()->type().is_dependent();
}

/* [temp.names]/4: `id`, followed by template arguments, names a member
   template of the class `c`, known in the template's definition */
Checked ExpressionRules::names_member_template(SyntaxElement id, Class c)
{
    if (Checked made = TemplateRules(context).complete(Type::of_class(c));
        !made)
        return made;
    if (!Type::of_class(c).is_complete())
        return context.ill_formed(id, "expr.ref",
                                  "member access into incomplete type '{}'",
                                  Type::of_class(c));
    Name name = context.name(id);
    auto member = MemberLookupRules(context).lookup(c, name, id);
    if (!member)
        return member.failure();
    if (member->found.empty()) {
        if (auto origin = refused_member(context, c, name))
            return context.refused_quietly(*origin);
        if (c.may_lack_members())
            return Failed{Failure::Diagnosed};
        return context.ill_formed(id, "expr.ref",
                                  "no member named '{}' in '{}'", name,
                                  Type::of_class(c));
    }
    /* (one of an overload set will do) */
    bool names_template = false;
    for (Declaration d : member->found)
        names_template = names_template || d.as_template();
    if (!names_template)
        return context.ill_formed(id, "temp.names",
                                  "'{}' does not name a template but is "
                                  "followed by template arguments",
                                  name);
    return done;
}

/* [basic.lookup.classref]/1: whether the entire postfix-expression's
   context has a class template of the name `id`: a < after it is no
   operator, whatever class the object has */
bool ExpressionRules::names_class_template(SyntaxElement id)
{
    if (!id.is_identifier())
        return false;
    Diagnostics::Trap trap(context);
    auto found = NameLookup(context).unqualified(context.name(id), id);
    if (!found)
        return false;
    auto first = found->first();
    return first && injected_template(*first);
}

/* [expr.ref]/2: "For the first option (dot) the first expression shall be
   a glvalue.  For the second option (arrow) the first expression shall be
   a prvalue having pointer type.  The expression E1->E2 is converted to
   the equivalent form (*(E1)).E2" */
Analysed<MemberLookup>
ExpressionRules::member_lookup(PostfixOperationMemberAccess written, bool whole)
{
    bool arrow = written.op().is(PreprocessingOpOrPunc::Arrow);
    SyntaxElement member = written.member();
    QualifiedId qualified;
    if (!member.is_token() && QualifiedId::accepts(member.kind())) {
        qualified = QualifiedId(member);
        member = qualified.unqualified_id();
        if (!member)
            member = qualified.identifier();
        if (!member)
            member = syntax::template_of_qualified_id(qualified);
        if (!member)
            return context.not_yet(qualified, "class.qual",
                                   "a member named by this qualified-id");
    }
    /* [temp.names]/3: a member named by a template-id, its template's
       explicit arguments read at the call */
    syntax::UnqualifiedName parts = syntax::unqualified_name(member);
    SyntaxElement id = parts.name;
    Optional<SyntaxElement> specified;
    if (parts.template_id)
        specified = member;
    ConversionFunctionId conversion = syntax::conversion_declarator_id(id);
    if (!names_function(id) && !conversion)
        return context.not_yet(member, "expr.ref",
                               "a member named by other than an identifier");
    auto object = expression(written.object());
    if (!object)
        return object.failure();
    if (whole && !qualified && !specified && !conversion &&
        id.is_identifier()) {
        Location place = context.location(id);
        auto plain = plain_member(place, *object, context.name(id), arrow);
        if (!plain)
            return plain.failure();
        if (*plain)
            return MemberLookup{.object = *object,
                                .place = place,
                                .name = context.name(id),
                                .made = *plain};
    }
    /* [class.qual]: E1.B::x: looked up in B */
    Optional<Class> naming;
    Optional<Type> dependent_qualifier;
    WrittenQualifier levels;
    if (qualified) {
        auto named =
            object_qualifier(qualified.nested_name_specifier(), *object);
        if (!named)
            return named.failure();
        levels = named->written;
        if (named->dependent)
            dependent_qualifier = *named->dependent;
        else if (auto e = named->region->owner()->as_enumeration()) {
            auto of = enumerator_class(*e, *named->region, *object, id);
            if (!of)
                return of.failure();
            naming = *of;
        } else
            naming = *named->region->owner()->as_class();
    }
    Optional<Type> converts_to;
    if (conversion) {
        DeclarationRules declarations(context);
        auto type =
            ConversionFunctionRules(declarations).conversion_type(conversion);
        if (!type)
            return type.failure();
        converts_to = *type;
    }
    /* [expr.ref]/2: "For the first option (dot) the first expression shall be
       a glvalue" of class type; (a pseudo-destructor's may be a pointer) */
    if (!arrow && !qualified && !conversion && id.is_token() &&
        object->is_type_dependent())
        if (auto pointer = always_pointer(*object))
            return not_a_class(context.location(written.op()), *pointer);
    /* [temp.dep.expr]/5: what a dependent object, qualifier or
       conversion-function-id names waits */
    bool waits = object->is_type_dependent() ||
                 dependent_qualifier.has_value() ||
                 (converts_to && converts_to->is_dependent());
    Optional<MemberLookup> found;
    if (!waits) {
        auto looked_up = member_lookup(
            context.location(written.op()), id, context.location(id), *object,
            context.name(id), arrow, naming, converts_to);
        if (!looked_up)
            return looked_up.failure();
        found = *looked_up;
        waits = found->dependent;
    }
    if (waits) {
        /* [temp.names]/4: `template` is written where the object's type is
           not known: a cast's to a class of no template is, whatever its
           operand, and the member is found now */
        Optional<Class> known;
        if (parts.template_id && !naming && !dependent_qualifier)
            known = cast_to_known_class(*object);
        if (known) {
            if (Checked named = names_member_template(id, *known); !named)
                return named.failure();
        } else if (parts.template_id && !names_class_template(id) &&
                   !names_known_binding(*object)) {
            if (Checked keyword =
                    TemplateArgumentRules::after_template_keyword(context, id);
                !keyword)
                return keyword.failure();
        }
        Type qualifier = Type::placeholder();
        if (naming)
            qualifier = Type::of_class(*naming);
        if (dependent_qualifier)
            qualifier = *dependent_qualifier;
        DeclarationRules declarations(context);
        auto named = TemplateArgumentRules(declarations)
                         .written_member_name(qualifier, parts);
        if (!named)
            return named.failure();
        return MemberLookup{.object = *object,
                            .member = id,
                            .place = context.location(id),
                            .name = named->as_dependent_name()->name,
                            .found = {},
                            .arrow = arrow,
                            .dependent = true,
                            .written = *named,
                            .written_qualifier = levels};
    }
    MemberLookup looked_up = *found;
    looked_up.specified = specified;
    looked_up.qualified = naming.has_value();
    looked_up.naming = naming;
    looked_up.written_qualifier = levels;
    /* [temp.names]/5: "A name prefixed by the keyword template shall be a
       template-id or the name shall refer to a class template or an alias
       template" (clang, of a function without <: "'x' following the
       'template' keyword does not refer to a template") */
    if (written.template_keyword() && !parts.template_id &&
        !found->found.empty() && !found->found.first()->as_template())
        return context.ill_formed(member, "temp.names",
                                  "'{}' following the 'template' keyword does "
                                  "not refer to a template",
                                  context.name(id));
    return looked_up;
}

Analysed<MemberLookup> ExpressionRules::member_lookup(
    Location op, SyntaxElement written, Location member, Expression object,
    Name name, bool arrow, Optional<Class> naming, Optional<Type> conversion)
{
    Type type = object.type();
    MemberLookup dependent{.object = object,
                           .member = written,
                           .place = member,
                           .name = name,
                           .found = {},
                           .arrow = arrow,
                           .dependent = true};
    /* [temp.dep.expr]/5: "A class member access expression is
       type-dependent if ... the type of the object expression is
       dependent" */
    if (type.is_dependent())
        return dependent;
    Optional<Expression> arrow_object;
    if (arrow) {
        arrow_object = object;
        /* (clang: "member reference type 'S' is not a pointer; did you
           mean to use '.'?", of a class; of another type,
           "... is not a structure or union") */
        if (type.as_class()) {
            if (Checked made = TemplateRules(context).complete(type); !made)
                return made.failure();
            /* [temp.dep.type]/9: as below */
            if (!type.is_complete() &&
                !context.in_definition_of(*type.as_class()) &&
                type.is_instantiation_dependent())
                return dependent;
            auto pointed = arrow_operand(op, object);
            if (!pointed)
                return pointed.failure();
            /* (the specialization's operator-> names the class) */
            if (pointed->type().is_dependent())
                return dependent;
            object = *pointed;
            type = object.type();
        }
        /* [temp.dep.type]/6, /9: a class of a template's definition, defined
           later or with a dependent base: a specialization's may have the
           operator-> */
        if (auto of = type.as_class();
            of && of->is_pattern() &&
            (!type.is_complete() || of->dependent_base_count()))
            return dependent;
        if (type.as_class()) {
            Failed failed = context.ill_formed(
                op, "expr.ref",
                "member reference type '{}' is not a pointer; did you mean "
                "to use '.'?",
                type);
            if (context.is_trapping())
                return failed;
            /* (clang goes on as if it were written) */
            arrow = false;
            arrow_object = none_value;
        }
    }
    if (arrow) {
        auto pointer = InitializationRules(context).pointer_value(object);
        if (!pointer)
            return pointer.failure();
        auto pointed = pointer->type().as_pointer();
        if (!pointed)
            return not_a_class(op, type);
        type = pointed->pointee();
        object = new (context) Indirection(object.where(), *pointer, type);
    } else if (auto pointer = type.as_pointer();
               pointer && pointer->pointee().as_class()) {
        return context.ill_formed(op, "expr.ref",
                                  "member reference type '{}' is a pointer; "
                                  "did you mean to use '->'?",
                                  type);
    }
    /* [ext:clang_ext_vector_type]: the name is one of lanes */
    if (auto vector = type.as_vector(); vector && vector->is_extended())
        return MemberLookup{
            .object = object, .place = member, .name = name, .arrow = arrow};
    auto class_ = type.as_class();
    Optional<Class> through;
    /* [impl.clang]: a member of an _Atomic class has no access */
    if (!class_ && type.atomic_value().as_class())
        return context.ill_formed(op, "ext:clang_atomic",
                                  "accessing a member of an atomic structure "
                                  "or union is undefined behavior");
    if (!class_)
        return not_a_class(op, type);
    /* [expr.ref]/4: "The class type shall be complete unless the class
       member access appears in the definition of that class." (clang:
       "member access into incomplete type 'T'"; in the class's own
       definition, a member function's body is analysed once it is
       complete) */
    if (Checked made = TemplateRules(context).complete(type); !made)
        return made.failure();
    /* [temp.dep.type]/9: a member class of a template's definition that
       is defined later, as each specialization has it */
    if (!type.is_complete() && !context.in_definition_of(*class_) &&
        type.is_instantiation_dependent())
        return dependent;
    bool in_class = context.in_definition_of(*class_);
    /* (clang: not in the class's own declarations either, but in a member's
       declarator after its parameters, and of a concept asked there) */
    bool early = in_class && !context.in_member_declarator &&
                 !context.declarator_object() && !context.concept_asked &&
                 !Declaration(*class_).scope().is_templated() &&
                 !class_->is_pattern();
    /* ([temp.inst]/2: a specialization being instantiated is in its
       definition, wherever the access substituted now was written: a
       member function template's default template argument names it) */
    if (class_->instantiation() == Instantiation::Defining) {
        in_class = true;
        early = false;
    }
    if (!type.is_complete() && (!in_class || early)) {
        Failed failed = context.ill_formed(
            op, "expr.ref", "member access into incomplete type '{}'",
            type.unqualified());
        const char *where = "forward declaration of '{}'";
        if (in_class)
            where = "definition of '{}' is not complete until the closing '}'";
        context.note(class_->where(), where, Declaration(*class_));
        return failed;
    }
    /* [expr.ref]/7, [class.access.base]/5: the object as one of the class
       that names the member */
    if (naming && !(Declaration(*naming) == Declaration(*class_))) {
        /* [temp.dep.type]/6: of the current instantiation, through a
           dependent base as each specialization has it */
        if (!class_->derives_from(*naming) && class_->is_pattern() &&
            class_->dependent_base_count())
            return dependent;
        if (!class_->derives_from(*naming))
            return context.ill_formed(member, "class.qual",
                                      "'{}' is not a member of class '{}'",
                                      name, type.unqualified());
        /* (/6.1, /6.3.1, /6.5: a member that is of no object converts none:
           its class may be a base class more than once) */
        bool converted = class_->find_base(*naming).count == 1 || conversion;
        if (!converted) {
            auto named =
                MemberLookupRules(context).lookup(*naming, name, member);
            if (!named)
                return named.failure();
            for (Declaration d : named->found)
                converted = converted || !names_no_object(d);
        }
        if (converted) {
            if (Checked checked = InitializationRules(context).base_conversion(
                    op, *class_, *naming, false);
                !checked)
                return checked.failure();
            if (object.category() == ValueCategory::Prvalue)
                object = new (context) Materialize(object);
            object = new (context) BaseSubobject(object, *naming);
            type = object.type();
        }
        through = class_;
        class_ = naming;
    }
    /* [class.member.lookup]/3: "The lookup set for f in C, called S(f,C),
       consists of two component sets: the declaration set, a set of
       members named f; and the subobject set" */
    LookupResult found;
    /* [temp.dep.type]/9: an object of a class with a dependent base, outside
       the class: an unknown specialization's member, which another base may
       have too */
    if (class_->is_pattern() && class_->dependent_base_count() && !naming) {
        bool inside = false;
        for (Optional<Scope> at = context.scope(); at; at = at->enclosing())
            inside = inside || *at == class_->members();
        if (!inside)
            return dependent;
    }
    if (conversion) {
        auto named =
            conversion_lookup(member, *class_, *conversion, type.qualifiers());
        if (!named)
            return named.failure();
        found = *named;
    } else {
        auto looked_up =
            MemberLookupRules(context).lookup(*class_, name, member);
        if (!looked_up)
            return looked_up.failure();
        found = looked_up->found;
    }
    /* [impl.sema]: a member whose declaration was refused */
    if (found.empty())
        if (auto origin = refused_member(context, *class_, name))
            return context.refused_quietly(*origin);
    /* [temp.dep.type]/6: "A name is a member of an unknown specialization
       if it is ... An id-expression denoting the member in a class member
       access expression in which either ... the type of the object
       expression is the current instantiation, the current instantiation
       has at least one dependent base class, and name lookup of the
       id-expression does not find a member" */
    if ((found.empty() && class_->dependent_base_count()) || found.base_using())
        return dependent;
    /* [temp.dep.expr]/3: of "a variable declared with a type that contains a
       placeholder type where the initializer is type-dependent", type-dependent
       and not of the current instantiation */
    if (found.empty() && object.kind() == ExpressionKind::Name)
        if (auto variable = object.named().as_variable();
            variable && variable->declared_type().has_placeholder())
            return dependent;
    if (found.empty() && class_->may_lack_members())
        return Failed{Failure::Diagnosed};
    /* [impl.clang]: a local class of a template is dependent */
    if (found.empty() && Declaration(*class_).scope().is_block() &&
        Declaration(*class_).scope().is_templated())
        return dependent;
    if (found.empty())
        return context.ill_formed(member, "expr.ref",
                                  "no member named '{}' in '{}'", name,
                                  type.unqualified());
    /* (of functions, once one is chosen: a static member converts no
       object, member_function_call) */
    if (through && !found.first()->as_function() &&
        !found.first()->as_template())
        if (Checked checked =
                AccessRules(context).base_accessible(op, *through, *naming);
            !checked)
            return checked.failure();
    return MemberLookup{.object = object,
                        .member = written,
                        .place = member,
                        .name = name,
                        .found = found,
                        .arrow = arrow,
                        .arrow_object = arrow_object,
                        .through = through};
}

Analysed<LookupResult>
ExpressionRules::conversion_lookup(Location at, Class c, Type type,
                                   Optional<CvQualifiers> object)
{
    OwnedArray<Declaration> found;
    if (Checked known = UserConversionRules(context, true).visible(c, found);
        !known)
        return known.failure();
    /* ([over.match.funcs]: those to the one type differ in their cv- and
       ref-qualifiers, by which the call chooses) */
    ScratchFrame<Declaration> to_type(context.scratch);
    for (Declaration d : found)
        if (auto f = d.as_function(); f && f->declared_return_type() == type)
            to_type.append(d);
    if (to_type.size() == 1)
        return LookupResult::conversion_function(to_type[0]);
    if (!to_type.empty())
        return context.found_together(to_type.span());
    /* [temp.deduct.conv]: a conversion function template, deduced for the
       type named */
    Optional<Function> deduced;
    Optional<Template> best;
    TemplateRules templates(context);
    for (Declaration d : found) {
        auto of = d.as_template();
        if (!of || type.has_placeholder())
            continue;
        templates.called_at = at;
        auto made = templates.conversion_candidate(*of, type);
        if (!made)
            return made.failure();
        if (!*made || (*made)->declared_return_type() != type)
            continue;
        /* [over.match.best]/2.1: called on `object`, the function whose
           implicit object parameter adds the fewest qualifiers to it */
        if (object) {
            CvQualifiers own = (*made)->object_qualifiers();
            if (!((own | *object) == own))
                continue;
            if (deduced) {
                CvQualifiers other = deduced->object_qualifiers();
                bool more = (own | other) == own;
                bool less = (own | other) == other;
                if (more && !less)
                    continue;
                if (less && !more)
                    best = none_value;
            }
        }
        /* [temp.func.order]/2 */
        if (best && templates.more_specialized_conversion(*best, *of))
            continue;
        if (best && !templates.more_specialized_conversion(*of, *best))
            return context.not_yet(at, "temp.deduct.conv",
                                   "a conversion-function-id that several "
                                   "templates match");
        best = *of;
        deduced = **made;
    }
    if (deduced)
        return LookupResult::conversion_function(Declaration(*deduced));
    /* (a dependent base may have it: nothing found here) */
    if (c.dependent_base_count() || c.has_lost_members())
        return LookupResult();
    return context.ill_formed(at, "expr.ref",
                              "no member named 'operator {}' in '{}'", type,
                              Declaration(c));
}

Analysed<Expression>
ExpressionRules::member_access(PostfixOperationMemberAccess written)
{
    auto looked_up = member_lookup(written, true);
    if (!looked_up)
        return looked_up.failure();
    if (looked_up->made)
        return *looked_up->made;
    return member_expression(*looked_up);
}

/* OPTIMIZATION: [expr.ref]/6.2 of a complete class that is no template's: its
   own data member, found first, is all that the name means.  The conversions,
   the availability and the access are the general path's */
Analysed<Optional<Expression>> ExpressionRules::plain_member(Location member,
                                                             Expression object,
                                                             Name name,
                                                             bool arrow)
{
    Type type = object.type();
    if (arrow) {
        auto pointer = type.as_pointer();
        if (!pointer)
            return Optional<Expression>();
        type = pointer->pointee();
    }
    auto c = type.as_class();
    if (!c || !c->is_defined() || c->specialization() || c->is_closure() ||
        c->is_pattern() || context.watch() || context.is_trapping())
        return Optional<Expression>();
    LookupResult found = LookupResult::in(c->members(), name);
    auto entry = found.first_entry();
    if (!entry || entry->is_using())
        return Optional<Expression>();
    auto data = found.first()->as_data_member();
    if (!data || ++found.begin() != found.end())
        return Optional<Expression>();
    if (arrow) {
        auto pointer = InitializationRules(context).pointer_value(object);
        if (!pointer)
            return pointer.failure();
        object = new (context) Indirection(object.where(), *pointer, type);
    }
    if (Checked usable = available(context, member, *data); !usable)
        return usable.failure();
    if (Checked checked = AccessRules(context).accessible(
            member, *data, *c, none_value, none_value);
        !checked)
        return checked.failure();
    return Optional<Expression>(
        data_member_access(member, object, *data, arrow));
}

/* [over.over]/1: E1.f<args> not called: the set of the static member
   functions, E1 evaluated all the same ([expr.ref]/1) */
Analysed<Expression>
ExpressionRules::member_template_set(const MemberLookup &member)
{
    Analysed<Expression> set = Failed{Failure::Diagnosed};
    if (member.specified) {
        set = overload_set(*member.specified, member.found, member.specified,
                           none_value, {.levels = WrittenQualifier::Unnamed});
    } else {
        ScratchFrame<Declaration> candidates(context.scratch);
        for (Declaration d : member.found)
            candidates.append(d);
        OwnedArray<TemplateArgument> given;
        for (TemplateArgument argument :
             context.specialization(*member.substituted).arguments())
            given.append(argument);
        Template first = *member.found.first()->as_template();
        Expression made = new (context)
            OverloadSetNode(member.place, candidates.span(),
                            Specializations(context).written(
                                first, {given.data(), given.size()}),
                            false, false);
        set = OverloadedAddress(context).alone(made);
    }
    if (!set)
        return set;
    Expression object = member.object;
    if (object.kind() == ExpressionKind::Name ||
        (object.kind() == ExpressionKind::Indirection &&
         object.operand().kind() == ExpressionKind::This))
        return *set;
    set = OverloadedAddress(context).settled(*set);
    if (!set)
        return set;
    return new (context) CommaResult(member.place, object, *set);
}

Analysed<Expression>
ExpressionRules::member_expression(const MemberLookup &member)
{
    if (member.dependent) {
        Type named = member.written.value_or(
            context.dependent_name_type(Type::placeholder(), member.name));
        return new (context)
            DependentMemberNode(member.place, member.object, named,
                                member.arrow, member.written_qualifier);
    }
    Optional<Template> variable_template;
    if (member.specified || member.substituted) {
        auto t = member.found.first()->as_template();
        if (!t && !member.found.first()->as_function())
            return context.ill_formed(member.place, "temp.names",
                                      "'{}' following the 'template' keyword "
                                      "does not refer to a template",
                                      member.name);
        if (!t || t->templated() != DeclarationKind::Variable)
            return member_template_set(member);
        variable_template = *t;
    }
    if (member.object.type().as_vector())
        return vector_component(member.place, member.object, member.name);
    if (auto property = member.found.first()->as_property()) {
        if (Checked checked = AccessRules(context).accessible(
                member.place, *property, *member.object.type().as_class(),
                none_value, member.through);
            !checked)
            return checked.failure();
        return property_node(member.place, *property, member.object);
    }
    auto data_member = member.found.first()->as_data_member();
    if (!member.found.first()->as_function())
        if (Checked usable =
                available(context, member.place, *member.found.first());
            !usable)
            return usable.failure();
    if (data_member)
        if (Checked checked = AccessRules(context).accessible(
                member.place, *data_member, *member.object.type().as_class(),
                none_value, member.through);
            !checked)
            return checked.failure();
    /* /6.1: "If E2 is a static data member and the type of E2 is
       T, then E1.E2 is an lvalue; the expression designates the named
       member of the class"; /6.5: "If E2 is a member enumerator and the
       type of E2 is T, the expression E1.E2 is a prvalue" (E1 evaluated
       all the same, /1) */
    Optional<Expression> named;
    /* a static data member template's specialization */
    if (member.specified) {
        auto specialization = variable_template_id(
            SimpleTemplateId(*member.specified), member.found, {});
        if (!specialization)
            return specialization.failure();
        named = *specialization;
    } else if (variable_template) {
        ScratchFrame<TemplateArgument> given(context.scratch);
        for (TemplateArgument argument :
             context.specialization(*member.substituted).arguments())
            given.append(argument);
        auto valid = TemplateRules(context).arranged(*variable_template, given,
                                                     member.place);
        if (!valid)
            return valid.failure();
        if (!*valid)
            return context.ill_formed(member.place, "temp.names",
                                      "template arguments invalid for "
                                      "template '{}'",
                                      variable_template->name());
        auto variable = TemplateRules(context).variable_specialization(
            *variable_template, given.span(), member.place);
        if (!variable)
            return variable.failure();
        named = Expression(new (context) VariableName(member.place, *variable));
    } else if (auto variable = member.found.first()->as_variable()) {
        if (Checked defined =
                TemplateRules(context).variable_named(*variable, member.place);
            !defined)
            return defined.failure();
        named = Expression(new (context) VariableName(member.place, *variable));
    } else if (auto enumerator = member.found.first()->as_enumerator())
        named =
            Expression(new (context) EnumeratorName(member.place, *enumerator));
    /* /6.3.1: "If E1.E2 refers to a static member function and the type of
       E2 is “function of parameter-type-list returning T”, then E1.E2 is an
       lvalue"; /6.3.2: of a non-static one, "The expression can be used only
       as the left-hand operand of a member function call" */
    uint32_t declarations = 0;
    for (Declaration d : member.found) {
        (void)d;
        declarations++;
    }
    auto one = Optional<Function>();
    if (declarations == 1)
        one = member.found.first()->as_function();
    bool non_static = one && one->object_class();
    if (auto f = member.found.first()->as_function();
        f && member.member && !named && !non_static) {
        auto function = named_entity(member.member, member.found);
        if (!function)
            return function.failure();
        if (function->kind() == ExpressionKind::Name)
            named = *function;
        /* [over.over]/1: a set with static member functions, of which the
           target chooses (an object named has nothing to evaluate) */
        if (function->kind() == ExpressionKind::OverloadSet &&
            member.object.kind() == ExpressionKind::Name)
            for (Declaration d : member.found)
                if (auto g = d.as_function(); g && g->is_static_member()) {
                    context.names_object(*function);
                    return *function;
                }
    }
    /* (one static member function named by an instantiation) */
    if (one && !named && !non_static) {
        auto function = function_value(member.place, *one);
        if (!function)
            return function.failure();
        named = *function;
    }
    if (named) {
        if (Checked checked = AccessRules(context).accessible_found(
                member.place, member.found);
            !checked)
            return checked.failure();
        /* (an object named, or *this, has nothing to evaluate) */
        Expression object = member.object;
        while (object.kind() == ExpressionKind::Member &&
               !object.type().is_volatile())
            object = object.object();
        /* (but a reference's name, which a constant expression may not have,
           [expr.const]/5.12) */
        if ((object.kind() == ExpressionKind::Name &&
             !names_reference(context, object)) ||
            (object.kind() == ExpressionKind::Indirection &&
             object.operand().kind() == ExpressionKind::This))
            return *named;
        return new (context) CommaResult(member.place, member.object, *named);
    }
    /* (the call's operand is taken where the call is) */
    if (!data_member && member.found.all_functions()) {
        Failed failed = context.ill_formed(
            member.place, "expr.ref",
            "reference to non-static member function must be called");
        /* (a recovery point, clang's: the call without arguments, where the
           one function needs none) */
        if (context.is_trapping() || !non_static ||
            one->parameters().required())
            return failed;
        ScratchFrame<Expression> none(context.scratch);
        ScratchFrame<SyntaxElement> unwritten(context.scratch);
        return member_function_call(
            member.member, member.place, member.name, member.object,
            member.found, none, unwritten, member.place, none_value, none_value,
            member.qualified, member.through);
    }
    /* /6.4: "If `E2` is a nested type, the expression `E1.E2` is
       ill-formed." */
    Declaration found = *member.found.first();
    if (!data_member &&
        (found.as_class() || found.as_enumeration() || found.as_type_alias())) {
        const char *written = ".";
        if (member.arrow)
            written = "->";
        return context.ill_formed(member.place, "expr.ref",
                                  "cannot refer to type member '{}' in '{}' "
                                  "with '{}'",
                                  found.name(), member.object.type(), written);
    }
    if (!data_member)
        return context.not_yet(member.place, "expr.ref",
                               "a member other than a non-static data "
                               "member");
    return data_member_access(member.place, member.object, *data_member,
                              member.arrow);
}

/* [expr.ref]/6.2: "If E2 is a non-static data member and the type of E1
   is "cq1 vq1 X", and the type of E2 is "cq2 vq2 T", the expression
   designates the corresponding member subobject of the object designated
   by the first expression.  If E1 is an lvalue, then E1.E2 is an lvalue;
   otherwise E1.E2 is an xvalue. ... If E2 is declared to be a mutable
   member, then the type of E1.E2 is "vq12 T"." */
Expression ExpressionRules::data_member_access(Location at, Expression object,
                                               DataMember member, bool arrow)
{
    /* [class.temporary]/2: a temporary is materialized "when performing
       member access on a class prvalue" */
    if (object.category() == ValueCategory::Prvalue)
        object = new (context) Materialize(object);
    /* [expr.ref]/6.2: a member of a base class is the member of the
       object's base class subobject (lookup found it unambiguous) */
    object = to_member_class(object, member);
    /* /6: "If E2 is declared to have type “reference to T”, then E1.E2
       is an lvalue; the type of E1.E2 is T." */
    /* (a closure type's that captures a pack: of its pattern's type) */
    Type declared = member.type();
    if (auto pattern = declared.as_pack_expansion())
        declared = *pattern;
    if (auto reference = declared.as_reference())
        return new (context)
            DataMemberAccess(at, object, member, reference->referred(),
                             ValueCategory::Lvalue, arrow);
    CvQualifiers object_cv = object.type().qualifiers();
    if (member.is_mutable())
        object_cv.const_ = false;
    Type result = context.qualified(declared, object_cv);
    ValueCategory category = ValueCategory::Xvalue;
    if (object.is_lvalue())
        category = ValueCategory::Lvalue;
    return new (context)
        DataMemberAccess(at, object, member, result, category, arrow);
}

/* [class.derived]/2: the glvalue `object` as the subobject of the class
   that declares `member`: itself, or its base class subobject */
Expression ExpressionRules::to_member_class(Expression object,
                                            Declaration member)
{
    Class owner = *member.scope().owner()->as_class();
    Class of = *object.type().as_class();
    if (Declaration(of) == Declaration(owner))
        return object;
    /* [class.union.anon]/1: a member of an anonymous union is one of its
       object */
    if (auto holder = owner.anonymous_object())
        if (auto union_ = holder->as_data_member())
            return data_member_access(object.where(), object, *union_, false);
    return new (context) BaseSubobject(object, owner);
}

/* a default argument of a function declared in a block names `this` here, in
   no function defined within it */
bool ExpressionRules::this_in_default_argument() const
{
    if (!context.within.in_default_argument ||
        !context.within.default_argument_of)
        return false;
    Scope declared = *context.within.default_argument_of;
    bool within = false;
    bool in_block = false;
    for (Optional<Scope> s = context.scope(); s; s = s->enclosing()) {
        within = within || *s == declared;
        /* (a function's own block is met first when it is in the argument) */
        if (!within && s->function() && !context.active_lambda())
            return false;
        in_block = in_block || (within && s->kind() == ScopeKind::Block);
    }
    return within && in_block;
}

/* a class defined in a member function's block is analysed, and none of its
   members' declarators or initializers: the function's object is not its */
bool ExpressionRules::in_class_of_function() const
{
    if (context.declarator_object() || context.enclosing_initializer_class())
        return false;
    for (Optional<Scope> s = context.scope(); s; s = s->enclosing()) {
        if (s->function())
            return false;
        auto owner = s->owner();
        if (s->kind() == ScopeKind::Class && owner && owner->as_class())
            return !owner->as_class()->is_closure();
    }
    return false;
}

/* [expr.prim.this]/1: "The keyword this names a pointer to the object for
   which a non-static member function ([class.this]) is invoked"; /2: "If
   a declaration declares a member function or member function template of
   a class X, the expression this is a prvalue of type "pointer to
   cv-qualifier-seq X" between the optional cv-qualifier-seq and the end
   of the function-definition, member-declarator, or declarator." */
Analysed<Expression> ExpressionRules::this_expression(Location at)
{
    /* [dcl.fct.default]/8: "The keyword this may not appear in a default
       argument of a member function"; nor of a function declared in one's
       block */
    if (!context.active_lambda() && this_in_default_argument())
        return context.ill_formed(at, "dcl.fct.default",
                                  "default argument references 'this'");
    auto pointer = LambdaRules(context).this_pointer(at);
    if (!pointer)
        return pointer.failure();
    if (*pointer)
        return **pointer;
    Optional<Type> object = context.declarator_object();
    if (!object)
        return context.ill_formed(at, "expr.prim.this",
                                  "invalid use of 'this' outside of a "
                                  "non-static member function");
    return new (context) ThisPointer(at, context.pointer_to(*object));
}

Optional<Type> ExpressionRules::this_object()
{
    /* (within a lambda-expression, of the member function it is in) */
    Optional<Function> function = context.enclosing_function();
    if (auto lambda = context.active_lambda()) {
        while (lambda->outer)
            lambda = lambda->outer;
        function = lambda->enclosing;
        if (!function && lambda->initializer_class)
            return Type::of_class(*lambda->initializer_class);
    }
    if (function) {
        auto in = function->object_class();
        if (!in)
            return none_value;
        return Type::of_class(*in).qualified(function->object_qualifiers());
    }
    if (auto in = context.enclosing_initializer_class())
        return Type::of_class(*in);
    return context.declarator_object();
}

/* [class.mfct.non-static]/3, [class.access.base]/6: X::m of a non-static
   member of a base X of this class is (*this).X::m, `this` converted to X
   and the member named through an object of this class
   ([class.protected]/1) */
Checked ExpressionRules::qualified_member_access(Location at,
                                                 const LookupResult &found,
                                                 Optional<Class> of)
{
    Optional<Class> through;
    Optional<DataMember> member;
    if (auto first = found.first())
        member = first->as_data_member();
    if (of && member && derives_from_this_class(*of) &&
        implies_object(*member)) {
        through = this_object()->as_class();
        if (Checked converts =
                AccessRules(context).base_accessible(at, *through, *of);
            !converts)
            return converts;
    }
    /* [temp.dep.type]/5: (of a class a dependent base may be, the name is
       looked up again, and its access asked, once the bases are known:
       qualified_id) */
    if (member && !context.within.unevaluated && !implies_object(*member) &&
        inside_dependent_bases())
        return done;
    return AccessRules(context).accessible_found(at, found, through);
}

bool ExpressionRules::implies_object(Declaration member)
{
    Optional<Class> class_;
    if (auto object = this_object())
        class_ = object->as_class();
    /* (a member function template's, the class its scope is in) */
    Scope in = member.scope();
    if (in.is_template_parameters())
        in = *in.enclosing();
    Class of = *in.owner()->as_class();
    /* ([class.union.anon]/1: of the anonymous union, or a class it is in) */
    for (auto holder = of.anonymous_object();
         holder && holder->as_data_member() && !(class_ && *class_ == of);
         holder = of.anonymous_object())
        of = *holder->scope().owner()->as_class();
    Declaration owner = of;
    /* "if either ... C is X or a base class of X" */
    return class_ && (Declaration(*class_) == owner ||
                      class_->derives_from(*owner.as_class()));
}

/* [class.mfct.non-static]/3: "When an id-expression ([expr.prim.id]) that
   is not part of a class member access syntax ([expr.ref]) and not used
   to form a pointer to member ([expr.unary.op]) is used in a member of
   class X in a context where this can be used ([expr.prim.this]), if name
   lookup ([basic.lookup]) resolves the name in the id-expression to a
   non-static non-type member of some class C, and if either the
   id-expression is potentially evaluated or C is X or a base class of X,
   the id-expression is transformed into a class member access expression
   ([expr.ref]) using (*this) ([class.this]) as the postfix-expression to
   the left of the . operator."  The object `*this`, or clang's error
   where there is no `this` */
Analysed<Expression> ExpressionRules::implicit_object(Location at,
                                                      Declaration member)
{
    if (!implies_object(member)) {
        /* [expr.prim.id]/2.3: "if that id-expression denotes a non-static
           data member and it appears in an unevaluated operand": of an
           object that is never evaluated */
        if (context.within.unevaluated && member.as_data_member()) {
            Type object = Type::of_class(*member.scope().owner()->as_class());
            return new (context) Indirection(
                at, new (context) ThisPointer(at, context.pointer_to(object)),
                object);
        }
        if (member.as_function())
            return context.ill_formed(at, "class.mfct.non-static",
                                      "call to non-static member function "
                                      "without an object argument");
        /* [expr.prim.id]/2.3: "if that id-expression denotes a non-static
           data member and it appears in an unevaluated operand" */
        if (context.within.unevaluated)
            return context.not_yet(at, "expr.prim.id",
                                   "a non-static data member named without "
                                   "an object in an unevaluated operand");
        return context.ill_formed(at, "class.mfct.non-static",
                                  "invalid use of non-static data member "
                                  "'{}'",
                                  member.name());
    }
    auto pointer = this_expression(at);
    if (!pointer)
        return pointer.failure();
    return new (context)
        Indirection(at, *pointer, pointer->type().as_pointer()->pointee());
}

Analysed<Optional<Expression>>
ExpressionRules::implied_object(Location at, const LookupResult &functions)
{
    Optional<Declaration> non_static;
    bool static_too = false;
    for (Declaration d : functions) {
        Optional<Function> f = d.as_function();
        /* [temp.mem]/1: a member function template, by its pattern */
        if (auto t = d.as_template())
            if (auto pattern = t->pattern())
                f = pattern->as_function();
        if (f && f->is_called_on_object())
            non_static = d;
        else
            static_too = true;
    }
    if (!non_static || !implies_object(*non_static))
        return Optional<Expression>();
    /* [expr.prim.lambda.capture]/8: a lambda-expression captures the object
       only once a non-static member is chosen (member_function_call) */
    Restore<uint32_t> unused(context.within.unevaluated);
    if (static_too && context.active_lambda())
        context.within.unevaluated++;
    auto object = implicit_object(at, *non_static);
    if (!object)
        return object.failure();
    return Optional<Expression>(*object);
}

/* clang: "member reference base type 'int' is not a structure or union",
   of an _Atomic(int) too */
Failed ExpressionRules::not_a_class(Location op, Type type)
{
    return context.ill_formed(op, "expr.ref",
                              "member reference base type '{}' is not a "
                              "structure or union",
                              type.atomic_value());
}

} // namespace cplusplus::sema

} // extern "C++"
