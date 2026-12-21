/*
 * constructor-call.cpp: [dcl.init]/17.6.2 and [over.match.ctor]: an object
 * of class type initialized by a constructor.
 */
#include "initialization.h"
#include "../../context/expression-nodes.h"
#include "../class/access.h"
#include "../overload/overload-resolution.h"

namespace cplusplus::sema2
{

/* [dcl.init]/17.6.2: "Otherwise, if the initialization is
   direct-initialization, or if it is copy-initialization where the
   cv-unqualified version of the source type is the same class as, or a
   derived class of, the class of the destination, constructors are
   considered.  The applicable constructors are enumerated
   ([over.match.ctor]), and the best one is chosen through overload
   resolution ([over.match])."  The implicit copy constructor
   ([class.copy.ctor]/6) is no function of the model: an argument of the
   class is copied as copy-initialization copies it, unless the class
   declares one */
Analysed<Expression>
InitializationRules::construct(SyntaxElement at, Class c,
                               const ScratchFrame<Expression> &arguments,
                               bool list_arguments)
{
    Type type = Type::of_class(c);
    if (arguments.size() == 1 && arguments[0].type().unqualified() == type &&
        !c.declares_copy_constructor())
        return copy_initialize(type, arguments[0]);
    if (!c.has_constructors()) {
        /* [dcl.init]/8.2: a class without a user-provided default
           constructor is zero-initialized, then default-initialized (by
           its implicit default constructor, when that is non-trivial) */
        if (arguments.empty()) {
            if (auto made = default_initialize(at, c); !made)
                return made.failure();
            return new (context) ValueInitialized(at, type);
        }
        return context.not_yet(at, "dcl.init",
                               "a parenthesized initializer of a class "
                               "without constructors");
    }
    /* [class.copy.ctor]/6: an lvalue of the class copied by the implicit
       copy constructor a declared move constructor deleted (clang's
       message; a glvalue of a derived class is not analysed so) */
    auto move = c.deleting_move_constructor();
    if (move && arguments.size() == 1 &&
        arguments[0].category() == ValueCategory::Lvalue &&
        arguments[0].type().unqualified() == type) {
        Failed failed = context.ill_formed(
            at, "class.copy.ctor",
            "call to implicitly-deleted copy constructor of '{}'",
            Declaration(c));
        context.note(move->where(),
                     "copy constructor is implicitly deleted because '{}' "
                     "has a user-declared move constructor",
                     Declaration(c));
        return failed;
    }
    /* [over.match.ctor]/1: "the candidate functions are all of the
       constructors of the class of the object being initialized" */
    Name name = Name::constructor_of(Declaration(c).name());
    OverloadResolution resolution(context, context.location(at), name,
                                  arguments);
    for (Declaration d : context.lookup_in(c.members(), name))
        resolution.consider(*d.as_function());
    ScratchFrame<ConversionSequence> sequences(context.scratch);
    auto best = resolution.best_viable_function(sequences);
    if (!best)
        return best.failure();
    /* [class.access]/4: "access control is applied to it" */
    if (Checked checked = AccessRules(context).accessible(at, *best); !checked)
        return checked.failure();
    if (best->parameters().variadic())
        return context.not_yet(at, "class.ctor",
                               "a call of a variadic constructor");
    /* [over.match.ctor]/1: each parameter initialized as a call's is
       ([expr.call]/7) */
    InitializationRules initialization(
        context, {.kind = InitializedEntity::Kind::ConstructorArgument,
                  .written = at,
                  .constructed = c,
                  .from_list = list_arguments});
    ScratchFrame<Expression> converted(context.scratch);
    uint32_t i = 0;
    for (Parameter parameter : best->parameters()) {
        Analysed<Expression> value = arguments[i];
        if (sequences.empty())
            value =
                initialization.copy_initialize(parameter.type, arguments[i]);
        else
            value = initialization.convert_argument(parameter.type,
                                                    arguments[i], sequences[i]);
        if (!value)
            return value.failure();
        converted.append(*value);
        i++;
    }
    return new (context) Construction(at, *best, c, converted);
}

/* [dcl.init]/7: "To default-initialize an object of type T means: If T is
   a (possibly cv-qualified) class type, constructors are considered.  The
   applicable constructors are enumerated ([over.match.ctor]), and the
   best one for the initializer () is chosen through overload resolution";
   [class.default.ctor]/2: the implicit one may be deleted */
Analysed<Optional<Expression>>
InitializationRules::default_initialize(SyntaxElement at, Class c)
{
    if (c.has_constructors()) {
        ScratchFrame<Expression> none(context.scratch);
        auto made = construct(at, c, none);
        if (!made)
            return made.failure();
        return Optional<Expression>(*made);
    }
    if (!c.is_default_constructible()) {
        Failed failed = context.ill_formed(at, "class.default.ctor",
                                           "call to implicitly-deleted default "
                                           "constructor of '{}'",
                                           Declaration(c));
        deleted_because(c);
        return failed;
    }
    return Optional<Expression>();
}

/* clang's note on why the implicit default constructor of `c` is deleted
   ([class.default.ctor]/2.5): its first base or member that cannot be
   default-initialized */
void InitializationRules::deleted_because(Class c)
{
    for (BaseClass base : c.bases())
        if (!base.base.is_default_constructible()) {
            context.note(base.where,
                         "default constructor of '{}' is implicitly deleted "
                         "because base class '{}' has no default constructor",
                         Declaration(c), Declaration(base.base));
            return;
        }
    for (Declaration d : c.members()) {
        auto member = d.as_data_member();
        if (!member || member->default_initializer())
            continue;
        Type type = member->type();
        if (type.as_reference()) {
            context.note(d.where(),
                         "default constructor of '{}' is implicitly deleted "
                         "because field '{}' of reference type '{}' would "
                         "not be initialized",
                         Declaration(c), d.name(), type);
            return;
        }
        while (auto array = type.as_array())
            type = array->element();
        auto inner = type.as_class();
        if (type.is_const() &&
            !(inner && inner->is_const_default_constructible())) {
            context.note(d.where(),
                         "default constructor of '{}' is implicitly deleted "
                         "because field '{}' of const-qualified type '{}' "
                         "would not be initialized",
                         Declaration(c), d.name(), member->type());
            return;
        }
        if (inner && !inner->is_default_constructible()) {
            context.note(d.where(),
                         "default constructor of '{}' is implicitly deleted "
                         "because field '{}' has no default constructor",
                         Declaration(c), d.name());
            return;
        }
    }
}

} // namespace cplusplus::sema2
