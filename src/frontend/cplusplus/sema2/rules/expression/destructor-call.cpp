/*
 * destructor-call.cpp: [expr.prim.id.dtor] a destructor called by its name,
 * p->~T(), and of a scalar type a pseudo-destructor.  Ported from the old
 * analysis's sema/expression/destructor-call.cpp.
 */
#include "../../context/expression-nodes.h"
#include "../basic/qualified-lookup.h"
#include "../class/access.h"
#include "../declaration/declarations.h"
#include "../initialization/initialization.h"
#include "../template/templates.h"
#include "../../context/usual-deallocation.h"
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
    if (name.qualifier) {
        auto region = qualifier(context, name.qualifier);
        if (!region)
            return region.failure();
        if (region->dependent)
            return context.not_yet(name.type, "expr.prim.id.dtor",
                                   "a destructor's name with a dependent "
                                   "qualifier");
        /* [basic.lookup.qual]/6: "in a qualified-id of the form
           nested-name-specifier_opt type-name :: ~ type-name the second
           type-name is looked up in the same scope as the first" */
        ScratchFrame<SyntaxElement> levels(context.scratch);
        (void)syntax::nested_name_components(name.qualifier, &levels);
        if (levels.empty() || !name.type.is_identifier() ||
            !levels[levels.size() - 1].is_identifier() ||
            !(context.name(levels[levels.size() - 1]) ==
              context.name(name.type)))
            return context.not_yet(name.type, "basic.lookup.qual",
                                   "a destructor's name other than its "
                                   "qualifier's");
        auto owner = region->region->owner();
        auto of = Optional<Class>();
        if (owner)
            of = owner->as_class();
        if (!of)
            return context.not_yet(name.type, "expr.prim.id.dtor",
                                   "a qualified pseudo-destructor");
        named = Type::of_class(*of);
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
        if (!c->derives_from(*of))
            return context.ill_formed(
                at, "class.dtor",
                "destructor type '{}' in object destruction expression does "
                "not match the type '{}' of the object being destroyed",
                named, type);
        if (auto destructor = of->destructor())
            object = to_member_class(object, *destructor);
        else
            return context.not_yet(at, "class.dtor",
                                   "a base's implicit destructor called by "
                                   "name");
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
    if (!context.unevaluated)
        context.mark_constructed(*of, at);
    return new (context) DestructorCall(at, object, Type::of_class(*of),
                                        !qualified && virtual_destructor(*of));
}

} // namespace cplusplus::sema2
