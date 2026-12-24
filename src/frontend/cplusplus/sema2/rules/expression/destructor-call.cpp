/*
 * destructor-call.cpp: [expr.prim.id.dtor] a destructor called by its name,
 * p->~T(), and of a scalar type a pseudo-destructor.  Ported from the old
 * analysis's sema/expression/destructor-call.cpp.
 */
#include "../../context/expression-nodes.h"
#include "../basic/name-lookup.h"
#include "../basic/qualified-lookup.h"
#include "../class/access.h"
#include "../declaration/declarations.h"
#include "../initialization/initialization.h"
#include "../template/templates.h"
#include "../basic/usual-deallocation.h"
#include "expressions.h"

namespace cplusplus::sema2
{

/* a and b are the same type, cv-qualifiers aside ([expr.prim.id.dtor]/2) */
static bool same_unqualified(Type a, Type b)
{
    return a.unqualified() == b.unqualified();
}

/* [class.dtor]/14, [basic.lookup.classref]/3: "If the unqualified-id is
   ~type-name, the type-name is looked up in the context of the entire
   postfix-expression.  If the type T of the object expression is of a class
   type C, the type-name is also looked up in the scope of class C" */
Analysed<Optional<Expression>>
ExpressionRules::destructor_call(PostfixOperationCall written,
                                 PostfixOperationMemberAccess access)
{
    syntax::DestructorName name = syntax::destructor_name(access.member());
    if (!name.type)
        return Optional<Expression>();
    Location at = context.location(SyntaxElement(written.node));
    if (SyntaxElement(written.arguments()))
        return context.ill_formed(written.arguments(), "class.dtor",
                                  "a destructor takes no arguments");
    auto object = expression(access.object());
    if (!object)
        return object.failure();
    Expression glvalue = *object;
    if (access.op().is(PreprocessingOpOrPunc::Arrow)) {
        if (glvalue.type().as_class())
            return context.not_yet(access.op(), "over.ref",
                                   "operator-> of a class");
        if (!glvalue.is_type_dependent()) {
            auto pointer = InitializationRules(context).pointer_value(glvalue);
            if (!pointer)
                return pointer.failure();
            auto to = pointer->type().as_pointer();
            if (!to)
                return not_a_class(context.location(access.op()),
                                   glvalue.type());
            glvalue = new (context)
                Indirection(glvalue.where(), *pointer, to->pointee());
        } else {
            glvalue = *dependent_operation(at, DependentForm::Indirection, 0,
                                           glvalue);
        }
    }
    /* the type the name names: the object's own class by its name, or as
       looked up in the expression's context */
    Optional<Type> named;
    Optional<Class> c = glvalue.type().as_class();
    if (c && name.type.is_identifier() &&
        context.name(name.type) == Declaration(*c).name())
        named = Type::of_class(*c);
    if (c && !named && name.type.is_identifier())
        for (Declaration d :
             context.lookup_in(c->members(), context.name(name.type)))
            if (auto alias = d.as_type_alias())
                named = *alias;
    /* [basic.lookup.classref]/3: the name of a specialization's template is
       its injected-class-name, found in the class wherever the call is */
    if (!named && !name.qualifier) {
        /* (of a dependent `->`, the operand's pointee) */
        Type destroyed = glvalue.type();
        if (access.op().is(PreprocessingOpOrPunc::Arrow) &&
            glvalue.is_type_dependent())
            if (auto pointer = object->type().as_pointer())
                destroyed = pointer->pointee();
        Optional<Template> of;
        if (auto class_ = destroyed.as_class();
            class_ && class_->specialization())
            of = class_->specialization()->of();
        else if (auto specialized = destroyed.dependent_specialization())
            of = specialized->of();
        SyntaxElement template_name = name.type;
        if (!name.type.is_token() &&
            SimpleTemplateId::accepts(name.type.kind()))
            template_name = SimpleTemplateId(name.type).template_id().name();
        if (of && template_name.is_identifier() &&
            context.name(template_name) == of->name()) {
            auto visible = NameLookup(context).unqualified(
                context.name(template_name), template_name);
            if (!visible)
                return visible.failure();
            if (name.type.is_identifier() || visible->empty())
                named = destroyed.unqualified();
        }
    }
    /* (a pseudo-destructor's I::~I names the scalar type twice, of an
       object that is one or is still dependent) */
    bool twice = false;
    if (name.qualifier && name.type.is_identifier()) {
        ScratchFrame<SyntaxElement> levels(context.scratch);
        (void)syntax::nested_name_components(name.qualifier, &levels);
        twice = levels.size() == 1 && levels[0].is_identifier() &&
                context.name(levels[0]) == context.name(name.type);
    }
    bool scalar = glvalue.type().is_scalar();
    if (name.qualifier && scalar && !twice) {
        auto destroyed = scalar_qualified(at, name, glvalue.type());
        if (!destroyed)
            return destroyed.failure();
        named = *destroyed;
    }
    if (name.qualifier && !scalar && !(twice && glvalue.is_type_dependent())) {
        QualifyingScalar first;
        auto written_qualifier =
            qualifier(context, name.qualifier, false, first);
        if (!written_qualifier)
            return written_qualifier.failure();
        /* [temp.dep]: what both names mean is known at instantiation,
           where the object's type says whether they named it */
        if (first.named) {
            auto destroyed = second_type_name(name, first);
            if (!destroyed)
                return destroyed.failure();
            named = *destroyed;
        } else if (written_qualifier->dependent) {
            named = *written_qualifier->dependent;
        } else {
            auto qualified = destroyed_qualified(*written_qualifier, name.type);
            if (!qualified)
                return qualified.failure();
            named = *qualified;
        }
    }
    /* [basic.lookup.classref]/3: a name not found here may be found in the
       class of a dependent object, at instantiation */
    if (!named && !name.qualifier && glvalue.is_type_dependent() &&
        name.type.is_identifier()) {
        auto visible =
            NameLookup(context).unqualified(context.name(name.type), name.type);
        if (!visible)
            return visible.failure();
        if (visible->empty())
            named = context.dependent_name_type(Type::placeholder(),
                                                context.name(name.type));
    }
    if (!named) {
        auto type = DeclarationRules(context).simple_type_specifier(name.type);
        if (!type)
            return type.failure();
        named = *type;
    }
    auto made = destructor_values(at, glvalue, *named,
                                  static_cast<bool>(name.qualifier));
    if (!made)
        return made.failure();
    return Optional<Expression>(*made);
}

/* [class.dtor]/14, [class.mfct.non-static]/3: X::~X() in a member function,
   (*this).X::~X() */
Analysed<Expression>
ExpressionRules::own_destructor_call(PostfixOperationCall written,
                                     syntax::DestructorName name)
{
    Location at = context.location(SyntaxElement(written.node));
    auto class_ = qualifier(context, name.qualifier);
    if (!class_)
        return class_.failure();
    Optional<Type> named = class_->dependent;
    if (!named) {
        auto destroyed = destroyed_qualified(*class_, name.type);
        if (!destroyed)
            return destroyed.failure();
        named = *destroyed;
    }
    Optional<Type> own = this_object();
    if (own && !own->is_dependent() && !named->is_dependent()) {
        Optional<Class> c = own->as_class();
        Optional<Class> of = named->as_class();
        if (!c || !of ||
            (!same_unqualified(*own, *named) && !c->derives_from(*of)))
            own = none_value;
    }
    if (!own)
        return context.ill_formed(at, "class.mfct.non-static",
                                  "call to non-static member function "
                                  "without an object argument");
    if (SyntaxElement(written.arguments()))
        return context.ill_formed(written.arguments(), "class.dtor",
                                  "a destructor takes no arguments");
    auto pointer = this_expression(at);
    if (!pointer)
        return pointer.failure();
    Expression object = new (context)
        Indirection(at, *pointer, pointer->type().as_pointer()->pointee());
    return destructor_values(at, object, *named, true);
}

/* [basic.lookup.qual]/6: "the second type-name is looked up in the same
   scope as the first": the type it names, of an object of the scalar type
   `object` */
Analysed<Type> ExpressionRules::scalar_qualified(Location at,
                                                 syntax::DestructorName name,
                                                 Type object)
{
    QualifyingScalar first;
    auto before = qualifier(context, name.qualifier, false, first);
    if (!before)
        return before.failure();
    if (before->dependent)
        return *before->dependent;
    if (before->region) {
        Optional<Declaration> owner = before->region->owner();
        if (owner)
            if (auto e = owner->as_enumeration())
                first.named = Type::of_enumeration(*e);
        if (owner && !first.named)
            return context.ill_formed(
                at, "expr.prim.id.dtor",
                "'{}' does not refer to a type name in pseudo-destructor "
                "expression; expected the name of type '{}'",
                *owner, object);
        if (!first.named)
            return context.ill_formed(at, "expr.prim.id.dtor",
                                      "expected a type name before '::~'");
    }
    if (!first.named->is_dependent() && !same_unqualified(object, *first.named))
        return context.ill_formed(
            at, "expr.prim.id.dtor",
            "the type of object expression ('{}') does not match the type "
            "being destroyed ('{}') in pseudo-destructor expression",
            object, *first.named);
    return second_type_name(name, first);
}

/* /6: `name`, after the `~`, looked up where `first` was */
Analysed<Type> ExpressionRules::second_type_name(syntax::DestructorName name,
                                                 const QualifyingScalar &first)
{
    bool template_id =
        !name.type.is_token() && SimpleTemplateId::accepts(name.type.kind());
    SyntaxElement id = name.type;
    if (template_id)
        id = SimpleTemplateId(name.type).template_id().name();
    if (first.searched && id.is_identifier()) {
        auto found = QualifiedNameRules(context).lookup(
            *first.searched, context.name(id), id, LookupFor::Any);
        if (!found)
            return found.failure();
        if (auto declared = found->first()) {
            if (auto of = declared->as_template(); of && template_id)
                return DeclarationRules(context).template_id_type(
                    SimpleTemplateId(name.type), *of);
            if (auto alias = declared->as_type_alias(); alias && !template_id)
                return *alias;
            if (auto e = declared->as_enumeration(); e && !template_id)
                return Type::of_enumeration(*e);
        }
    }
    return DeclarationRules(context).simple_type_specifier(name.type);
}

/* [basic.lookup.qual]/6: "in a qualified-id of the form
   nested-name-specifier_opt type-name :: ~ type-name the second type-name
   is looked up in the same scope as the first": the class the qualifier
   names, which the second name names too (its injected-class-name, or a
   typedef-name found where the qualified-id is) */
Analysed<Type> ExpressionRules::destroyed_qualified(const Qualifier &qualifier,
                                                    SyntaxElement name)
{
    Optional<Class> of;
    Optional<Declaration> owner = qualifier.region->owner();
    if (owner)
        of = owner->as_class();
    if (owner && owner->as_namespace() && name.is_identifier())
        return context.ill_formed(name, "basic.lookup.qual",
                                  "no member named '~{}' in namespace '{}'",
                                  context.name(name), *owner);
    if (!of)
        return context.not_yet(name, "expr.prim.id.dtor",
                               "a qualified pseudo-destructor");
    Type destroyed = Type::of_class(*of);
    if (!name.is_identifier()) {
        auto type = DeclarationRules(context).simple_type_specifier(name);
        if (!type)
            return type.failure();
        if (type->unqualified() == destroyed)
            return destroyed;
    } else {
        Name written = context.name(name);
        if (written == Declaration(*of).name())
            return destroyed;
        auto found = NameLookup(context).unqualified(written, name);
        if (!found)
            return found.failure();
        if (auto first = found->first()) {
            Optional<Class> c = first->as_class();
            if (auto alias = first->as_type_alias())
                c = alias->as_class();
            if (auto t = first->as_template())
                if (auto made = of->specialization(); made && made->of() == *t)
                    c = *of;
            if (c && *c == *of)
                return destroyed;
        }
    }
    return context.ill_formed(name, "class.dtor",
                              "destructor type does not match the type '{}' "
                              "of the nested-name-specifier",
                              destroyed);
}

/* [expr.prim.id.dtor]/2: "If the id-expression names a pseudo-destructor, T
   shall be a scalar type and the id-expression shall appear as the right
   operand of a class member access that forms the postfix-expression of a
   function call"; "the type of the object expression shall be ... the same
   as T, ignoring cv-qualification" */
Analysed<Expression> ExpressionRules::destructor_values(Location at,
                                                        Expression object,
                                                        Type named,
                                                        bool qualified)
{
    if (object.is_type_dependent() || named.is_dependent())
        return new (context) DestructorCall(at, object, named, !qualified);
    Type type = object.type();
    /* [class.temporary]/2 */
    if (object.is_prvalue())
        object = new (context) Materialize(object);
    auto c = type.as_class();
    if (!c) {
        if (!type.is_scalar() || !same_unqualified(type, named))
            return context.ill_formed(
                at, "expr.prim.id.dtor",
                "the type of object expression ('{}') does not match the "
                "type being destroyed ('{}') in pseudo-destructor "
                "expression",
                type, named);
        return new (context) DestructorCall(at, object, named, false);
    }
    if (Checked complete = TemplateRules(context).complete(type); !complete)
        return complete.failure();
    if (!type.is_complete())
        return context.ill_formed(at, "expr.ref",
                                  "member access into incomplete type '{}'",
                                  type.unqualified());
    auto of = named.as_class();
    if (!of)
        return context.ill_formed(at, "class.dtor",
                                  "destructor type '{}' in object destruction "
                                  "expression does not match the type '{}' of "
                                  "the object being destroyed",
                                  named, type);
    if (!same_unqualified(type, named)) {
        /* (a base's: of the base class subobject) */
        if (!qualified || !c->derives_from(*of))
            return context.ill_formed(
                at, "class.dtor",
                "destructor type '{}' in object destruction expression does "
                "not match the type '{}' of the object being destroyed",
                named, type);
        object = new (context) BaseSubobject(object, *of);
    }
    auto destructor = of->destructor();
    if (destructor && destructor->is_deleted()) {
        Failed failed = context.ill_formed(at, "dcl.fct.def.delete",
                                           "attempt to use a deleted function");
        context.note(destructor->where(),
                     "'{}' has been explicitly marked deleted here",
                     Declaration(*destructor));
        return failed;
    }
    if (destructor)
        if (Checked checked =
                AccessRules(context).accessible(at, *destructor, *of);
            !checked)
            return checked.failure();
    /* [temp.inst]: a destructor written and not defined here destroys the
       subobjects where it is, so their destructors are not needed here (one
       defined later marks the class then) */
    if (!context.within.unevaluated && !of->is_pattern() &&
        !of->is_destroyed_elsewhere())
        context.mark_constructed(*of, at);
    return new (context) DestructorCall(at, object, Type::of_class(*of),
                                        !qualified && virtual_destructor(*of));
}

} // namespace cplusplus::sema2
