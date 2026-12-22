/*
 * list-initialization.cpp: [dcl.init.list] and [dcl.init.aggr] of an
 * object of class type: an aggregate's members from the elements, or a
 * constructor's arguments.
 */
#include "initialization.h"
#include "../template/templates.h"
#include "../../context/expression-nodes.h"
#include "../expression/constant-expression.h"
#include "../expression/expressions.h"
#include "../overload/implicit-conversion-sequence.h"

namespace cplusplus::sema2
{

static bool braced(SyntaxElement item)
{
    return !item.is_token() && BracedInitList::accepts(item.kind());
}

/* [dcl.init.list]/3: "List-initialization of an object or reference of
   type T is defined as follows", of a class */
Analysed<Expression> InitializationRules::class_list_initialize(
    Type destination, Class c, const ScratchFrame<SyntaxElement> &items,
    SyntaxElement at, bool copy)
{
    for (SyntaxElement item : items)
        if (item.is(PreprocessingOpOrPunc::Ellipsis))
            return context.not_yet(item, "temp.variadic", "a pack expansion");
    if (Checked made = TemplateRules(context).complete(destination); !made)
        return made.failure();
    if (!destination.is_complete())
        return context.not_yet(at, "dcl.init.list",
                               "list-initialization of an incomplete class");
    if (c.is_aggregate()) {
        /* /3.2: "If T is an aggregate class and the initializer list has a
           single element of type cv U, where U is T or a class derived
           from T, the object is initialized from that element (by
           copy-initialization for copy-list-initialization, or by
           direct-initialization for direct-list-initialization)." */
        Optional<Expression> first;
        if (items.size() == 1 && !braced(items[0])) {
            auto value = ExpressionRules(context).expression(items[0]);
            if (!value)
                return value.failure();
            Type source = value->type();
            if (source.unqualified() == Type::of_class(c) ||
                derived_to_base(source, Type::of_class(c)))
                return copy_initialize(destination, *value);
            first = *value;
        }
        /* /3.4: "Otherwise, if T is an aggregate, aggregate initialization
           is performed ([dcl.init.aggr])." */
        return aggregate_initialize(c, items, at, first);
    }
    /* /3.6: "Otherwise, if the initializer list has no elements and T is a
       class type with a default constructor, the object is
       value-initialized"; [dcl.init]/8.1: by its default constructor
       when it is user-provided */
    if (items.empty() && !c.has_constructors())
        return context.not_yet(at, "dcl.init",
                               "value-initialization of a class");
    /* /3.7: "Otherwise, if T is a class type, constructors are considered.
       The applicable constructors are enumerated and the best one is
       chosen through overload resolution ([over.match], [over.match.list])"
       (std::initializer_list constructors are not analysed yet) */
    ScratchFrame<Expression> arguments(context.scratch);
    for (SyntaxElement item : items) {
        if (braced(item))
            return context.not_yet(item, "over.match.list",
                                   "a braced-init-list as a constructor's "
                                   "argument");
        auto value = ExpressionRules(context).expression(item);
        if (!value)
            return value.failure();
        arguments.append(*value);
    }
    /* (clang's errors are at what is initialized) */
    SyntaxElement initialized = entity.written;
    if (!initialized)
        initialized = at;
    auto made = construct(initialized, c, arguments, true);
    if (!made || made->kind() != ExpressionKind::Construct)
        return made;
    /* [over.match.list]/1: "In copy-list-initialization, if an explicit
       constructor is chosen, the initialization is ill-formed." */
    if (copy && made->called().is_explicit())
        return context.ill_formed(initialized, "over.match.list",
                                  "chosen constructor is explicit in "
                                  "copy-initialization");
    /* "If a narrowing conversion (see below) is required to convert any of
       the arguments, the program is ill-formed." */
    uint32_t i = 0;
    /* (named: gcc's -Wdangling-reference on a temporary's range) */
    Function called = made->called();
    ParameterList parameters = called.parameters();
    for (Parameter parameter : parameters) {
        /* (the rest take their default arguments) */
        if (i == arguments.size())
            break;
        Expression argument = arguments[i++];
        if (!parameter.type.is_arithmetic() || !argument.type().is_arithmetic())
            continue;
        auto converted = pointer_value(argument);
        if (!converted)
            return converted.failure();
        if (Checked checked = check_narrowing(parameter.type, *converted);
            !checked)
            return checked.failure();
    }
    return made;
}

/* [dcl.init.aggr]/3: "When an aggregate is initialized by an initializer
   list as specified in [dcl.init.list], ... the explicitly initialized
   elements of the aggregate are the first n elements of the aggregate,
   where n is the number of elements in the initializer list"; /5: "For
   a non-union aggregate, each element that is not an explicitly
   initialized element is initialized as follows: If the element has a
   default member initializer ([class.mem]), the element is initialized
   from that initializer.  Otherwise, if the element is not a reference,
   the element is copy-initialized from an empty initializer list" */
Analysed<Expression> InitializationRules::aggregate_initialize(
    Class c, const ScratchFrame<SyntaxElement> &items, SyntaxElement at,
    Optional<Expression> first)
{
    if (c.key() == ClassKey::Union)
        return union_initialize(c, items, at, first);
    if (c.bases().begin() != c.bases().end())
        return context.not_yet(at, "dcl.init.aggr",
                               "aggregate initialization of a class with "
                               "base classes");
    OwnedArray<Expression> elements;
    uint32_t i = 0;
    for (Declaration d : c.members()) {
        auto member = d.as_data_member();
        if (!member)
            continue;
        Optional<Expression> analysed;
        if (i == 0)
            analysed = first;
        Analysed<Expression> element =
            aggregate_member(*member, at, i, items, analysed);
        if (i < items.size())
            i++;
        if (!element)
            return element.failure();
        elements.append(*element);
    }
    /* /3: "the number of elements in the initializer list ... shall not
       exceed the number of elements in the aggregate" (clang's words) */
    if (i < items.size())
        return context.ill_formed(items[i], "dcl.init.aggr",
                                  "excess elements in struct initializer");
    ScratchFrame<Expression> listed(context.scratch);
    for (Expression element : elements)
        listed.append(element);
    return new (context) AggregateInitialization(at, c, listed);
}

/* [dcl.init.aggr]/3.2: "If the initializer list is a brace-enclosed
   initializer-list, the explicitly initialized elements of the aggregate
   are the first n elements of the aggregate", a union's one; /5: "If the
   aggregate is a union and the initializer list is empty, then if any
   variant member has a default member initializer, that member is
   initialized from its default member initializer; otherwise, the first
   member of the union (if any) is copy-initialized from an empty
   initializer list" */
Analysed<Expression> InitializationRules::union_initialize(
    Class c, const ScratchFrame<SyntaxElement> &items, SyntaxElement at,
    Optional<Expression> first)
{
    /* [dcl.init.aggr]/19: "When a union is initialized with an
       initializer list, there shall not be more than one explicitly
       initialized element" (clang's words) */
    if (items.size() > 1)
        return context.ill_formed(items[1], "dcl.init.aggr",
                                  "excess elements in union initializer");
    Optional<DataMember> initialized;
    for (Declaration d : c.members()) {
        auto member = d.as_data_member();
        if (!member)
            continue;
        if (items.empty() && member->default_initializer()) {
            initialized = *member;
            break;
        }
        if (!initialized)
            initialized = *member;
    }
    ScratchFrame<Expression> listed(context.scratch);
    if (initialized) {
        Analysed<Expression> element =
            aggregate_member(*initialized, at, 0, items, first);
        if (!element)
            return element.failure();
        listed.append(*element);
        return new (context)
            AggregateInitialization(at, c, *initialized, listed);
    }
    if (!items.empty()) {
        return context.ill_formed(items[0], "dcl.init.aggr",
                                  "excess elements in union initializer");
    }
    return new (context) AggregateInitialization(at, c, listed);
}

/* [dcl.init.aggr]/4.2: "Otherwise, the element is copy-initialized from
   the corresponding initializer-clause or is initialized with the
   brace-or-equal-initializer of the corresponding
   designated-initializer-clause.  If that initializer is of the form
   assignment-expression or = assignment-expression and a narrowing
   conversion ([dcl.init.list]) is required to convert the expression,
   the program is ill-formed." */
Analysed<Expression>
InitializationRules::aggregate_element(DataMember member, SyntaxElement item,
                                       Optional<Expression> analysed)
{
    Type type = member.type();
    if (type.as_array())
        return context.not_yet(item, "dcl.init.aggr",
                               "aggregate initialization of an array member");
    if (braced(item))
        return list_initialize(type, BracedInitList(item), true);
    if (!analysed) {
        auto value = ExpressionRules(context).expression(item);
        if (!value)
            return value.failure();
        analysed = *value;
    }
    Optional<Expression> value = analysed;
    /* /4.2's note: "If the initializer-clause is an expression ... the
       element is initialized from it"; a subaggregate's elements without
       braces ([dcl.init.aggr]/16, brace elision) are not analysed yet */
    auto inner = type.as_class();
    auto given = value->type().as_class();
    bool same_class =
        inner && given && Type::of_class(*given) == Type::of_class(*inner);
    if (inner && !same_class && !derived_to_base(value->type(), type))
        return context.not_yet(item, "dcl.init.aggr", "brace elision");
    if (type.as_class())
        return copy_initialize(type, *value);
    return list_element(type, *value);
}

Analysed<Expression> InitializationRules::aggregate_member(
    DataMember member, SyntaxElement at, uint32_t i,
    const ScratchFrame<SyntaxElement> &items, Optional<Expression> analysed)
{
    if (i < items.size())
        return aggregate_element(member, items[i], analysed);
    if (auto initializer = member.default_initializer()) {
        if (Checked used = ConstantExpressionRules(context).default_initialized(
                member, context.enclosing_function());
            !used)
            return used.failure();
        return *initializer;
    }
    Type type = member.type();
    if (type.as_array())
        return context.not_yet(at, "dcl.init.aggr",
                               "an array member initialized by an empty "
                               "initializer list");
    if (auto inner = type.as_class()) {
        ScratchFrame<SyntaxElement> none(context.scratch);
        return class_list_initialize(type, *inner, none, at, true);
    }
    /* [dcl.init.list]/3.11: "if the initializer list has no elements, the
       object is value-initialized" */
    return value_initialize(type, context.location(at));
}

Analysed<Expression>
InitializationRules::list_values(Type destination, Location at,
                                 const ScratchFrame<Expression> &values)
{
    if (Checked made = TemplateRules(context).complete(destination); !made)
        return made.failure();
    if (!destination.is_complete())
        return context.not_yet(at, "dcl.init.list",
                               "list-initialization of an incomplete class");
    if (destination.as_array())
        return context.not_yet(at, "dcl.init.aggr",
                               "aggregate initialization of an array in an "
                               "instantiation");
    auto c = destination.as_class();
    if (!c) {
        /* [dcl.init.list]/3.11, /3.9 */
        if (values.empty())
            return value_initialize(destination, at);
        if (values.size() != 1)
            return context.ill_formed(at, "dcl.init.list",
                                      "excess elements in scalar "
                                      "initializer");
        if (destination.as_reference())
            return copy_initialize(destination, values[0]);
        return list_element(destination, values[0]);
    }
    /* /3.2, and a copy */
    if (values.size() == 1 &&
        (values[0].type().unqualified() == Type::of_class(*c) ||
         derived_to_base(values[0].type(), Type::of_class(*c))))
        return copy_initialize(destination, values[0]);
    if (c->is_aggregate() && !values.empty())
        return context.not_yet(at, "dcl.init.aggr",
                               "aggregate initialization in an "
                               "instantiation");
    auto made = construct(SyntaxElement(), at, *c, values, true);
    if (!made || made->kind() != ExpressionKind::Construct)
        return made;
    /* /3.7: "If a narrowing conversion ... is required to convert any of
       the arguments, the program is ill-formed." */
    uint32_t i = 0;
    Function called = made->called();
    ParameterList parameters = called.parameters();
    for (Parameter parameter : parameters) {
        if (i == values.size())
            break;
        Expression argument = values[i++];
        if (!parameter.type.is_arithmetic() || !argument.type().is_arithmetic())
            continue;
        auto converted = pointer_value(argument);
        if (!converted)
            return converted.failure();
        if (Checked checked = check_narrowing(parameter.type, *converted);
            !checked)
            return checked.failure();
    }
    return made;
}

} // namespace cplusplus::sema2
