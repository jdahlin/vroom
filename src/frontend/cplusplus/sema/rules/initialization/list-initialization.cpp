/*
 * list-initialization.cpp: [dcl.init.list] an object or reference
 * initialized from a braced-init-list.  The list is analysed first
 * (braced_list: each clause once, whatever type it is then given to), then
 * given to a type (list_initialize); an aggregate's elements are
 * aggregate-initialization.cpp's.
 */
module;

#include <stddef.h>
#include <stdint.h>
#include <string.h>

module cplusplus;

import :internal;
import :rules_initialization;
import :rules_template;
import :context;
import :rules_expression;
import :rules_overload;

extern "C++" {

namespace cplusplus::sema
{

/* [dcl.init]/1: an initializer-clause: an assignment-expression or a
   braced-init-list */
Analysed<Expression> InitializationRules::clause(SyntaxElement written)
{
    if (context.doomed())
        return context.doomed_failure();
    if (!written.is_token() && BracedInitList::accepts(written.kind()))
        return braced_list(BracedInitList(written));
    return ExpressionRules(context).operand_of_target(written);
}

/* [ext:gnu_designated_initializers]: an array designator's index */
Analysed<uint32_t> InitializationRules::designator_index(SyntaxElement written)
{
    auto index = ExpressionRules(context).expression(written);
    if (!index)
        return index.failure();
    if (index->is_type_dependent() || index->is_value_dependent())
        return context.not_yet(written, "dcl.init.aggr",
                               "a dependent array designator");
    auto value = pointer_value(*index);
    if (!value)
        return value.failure();
    if (!value->type().is_integral())
        return context.not_yet(written, "dcl.init.aggr",
                               "an array designator of this type");
    auto known = constant_value(*value);
    if (!known)
        return known.failure();
    if (!*known)
        return context.ill_formed(written, "dcl.init.aggr",
                                  "expression is not an integral constant "
                                  "expression");
    if ((**known).bits() > UINT32_MAX)
        return context.not_yet(written, "dcl.init.aggr",
                               "an array designator this large");
    return static_cast<uint32_t>((**known).low);
}

Analysed<Expression>
InitializationRules::designated_clause(syntax::ListClause written,
                                       Expression clause)
{
    ScratchFrame<syntax::DesignatorParts> parts(context.scratch);
    syntax::list_designators(written.designation, &parts);
    /* [ext:gnu_designated_initializers]: `.a[1].b = x` is the clause of the
       element `.a` designates, itself designated by `[1]`, and so on */
    Expression designated = clause;
    bool braces = written.direct;
    for (uint32_t k = parts.size(); k > 0; k--) {
        auto made = designated_part(written.designation, parts[k - 1],
                                    designated, braces);
        if (!made)
            return made;
        braces = false;
        designated = *made;
    }
    return designated;
}

/* one designator of a designation, on `clause` */
Analysed<Expression>
InitializationRules::designated_part(SyntaxElement designation,
                                     const syntax::DesignatorParts &one,
                                     Expression clause, bool braces)
{
    DesignatedElement element{.member = Name(0), .direct = braces};
    if (one.identifier) {
        element.member = context.name(one.identifier);
        return new (context) DesignatedNode(designation, clause, element);
    }
    element.array = true;
    auto first = designator_index(one.first);
    Analysed<uint32_t> last = first;
    if (one.last)
        last = designator_index(one.last);
    if (auto poison = poisoned(first, last))
        return *poison;
    element.first = *first;
    element.last = *last;
    if (one.last && element.last < element.first)
        return context.ill_formed(designation, "dcl.init.aggr",
                                  "array designator range [{}, {}] is empty",
                                  common::Int128{element.first},
                                  common::Int128{element.last});
    return new (context) DesignatedNode(designation, clause, element);
}

/* [ext:gnu_designated_initializers] what [dcl.init.aggr]/3.1 has not of C99's
   designators, each once a list */
void InitializationRules::c99_designators(
    const ScratchFrame<syntax::ListClause> &written)
{
    Optional<Location> designated, plain;
    bool nested = false, array = false;
    for (syntax::ListClause one : written) {
        if (!one.designation) {
            if (!plain)
                plain = context.location(one.item);
            continue;
        }
        Location at = context.location(one.designation);
        if (!designated)
            designated = at;
        ScratchFrame<syntax::DesignatorParts> parts(context.scratch);
        syntax::list_designators(one.designation, &parts);
        if (parts.size() > 1 && !nested) {
            nested = true;
            context.extension_warning(at, "c99-designator",
                                      "nested designators are a C99 extension");
        }
        for (syntax::DesignatorParts part : parts) {
            if (part.identifier || array)
                continue;
            array = true;
            context.extension_warning(context.location(part.first),
                                      "c99-designator",
                                      "array designators are a C99 extension");
        }
    }
    if (designated && plain) {
        context.extension_warning(
            *designated, "c99-designator",
            "mixture of designated and non-designated initializers in the "
            "same initializer list is a C99 extension");
        context.note(*plain, "first non-designated initializer is here");
    }
}

/* P1967R14 (C++26): an integer-literal for each byte */
void InitializationRules::embedded_clauses(SyntaxElement embedded,
                                           ScratchFrame<Expression> *out)
{
    StringUnits bytes = context.string_literal_units(embedded);
    for (uint32_t i = 0; i < bytes.count; i++)
        out->append(new (context) LiteralExpression(
            embedded, Type::fundamental(FundamentalType::Int),
            context.code_unit(bytes, i), LiteralCategory::Embedded));
}

/* OPTIMIZATION: an array of char, signed char or unsigned char whose clauses
   are #embed's, with or without small integer-literals beside them (the 0
   that ends a text): as by a string-literal of those bytes
   ([dcl.init.string]), but that the '\0' after them is no element.  Null for
   any other */
Optional<Expression> InitializationRules::embedded_array(Type destination,
                                                         BracedInitList list)
{
    auto array = destination.as_array();
    /* (a bound that depends is known at the instantiation) */
    if (!array || array->is_variable() || destination.is_dependent())
        return none_value;
    Type element = array->element();
    if (!element.is_integral() || element.is_enumeration())
        return none_value;
    FundamentalType to = element.unqualified().fundamental_type();
    if (to != FundamentalType::Char && to != FundamentalType::SignedChar &&
        to != FundamentalType::UnsignedChar)
        return none_value;
    ScratchFrame<syntax::ListClause> written(context.scratch);
    syntax::list_clauses(SyntaxRef(list), &written);
    SyntaxElement embedded;
    uint64_t count = 0;
    for (syntax::ListClause one : written) {
        if (one.designation || one.expansion || !one.item.is_token())
            return none_value;
        if (context.is_embedded(one.item)) {
            embedded = one.item;
            count += context.string_literal_units(one.item).count;
            continue;
        }
        if (context.literal_kind(one.item) != LiteralKind::IntegerLiteral ||
            context.literal_suffix_offset(one.item) ||
            !context.integer_literal_known(one.item) ||
            context.integer_literal_value(one.item) > 0x7f)
            return none_value;
        count++;
    }
    /* (too many: the clauses' error) */
    if (!embedded || count >= UINT32_MAX ||
        (array->has_bound() && count > array->bound()))
        return none_value;
    StringUnits bytes = context.string_literal_units(embedded);
    if (written.size() > 1) {
        OwnedArray<char> all;
        for (syntax::ListClause one : written) {
            if (!context.is_embedded(one.item)) {
                all.append(
                    static_cast<char>(context.integer_literal_value(one.item)));
                continue;
            }
            StringUnits part = context.string_literal_units(one.item);
            for (uint32_t i = 0; i < part.count; i++)
                all.append(static_cast<char>(context.code_unit(part, i)));
        }
        bytes = context.synthesized_units(all.data(), all.size());
    }
    if (!array->has_bound())
        destination = context.array_of(element, count);
    Type character = Type::fundamental(FundamentalType::Char);
    Expression literal = new (context) StringLiteralExpression(
        embedded,
        context.array_of(character.qualified({.const_ = true}),
                         Optional<uint64_t>(count + 1)),
        bytes);
    return Expression(new (context) ArrayCopy(literal, destination));
}

Analysed<Expression> InitializationRules::braced_list(BracedInitList list)
{
    ScratchFrame<syntax::ListClause> written(context.scratch);
    syntax::list_clauses(SyntaxRef(list), &written);
    c99_designators(written);
    ScratchFrame<Expression> clauses(context.scratch);
    /* the clauses are independent of each other */
    Failures failures;
    ExpansionChecks checks(context);
    for (syntax::ListClause one : written) {
        if (context.is_embedded(one.item)) {
            embedded_clauses(one.item, &clauses);
            continue;
        }
        checks.begin();
        auto value = clause(one.item);
        /* [temp.variadic]/5 */
        if (value && one.expansion) {
            checks.expanded(one.expansion, *value);
            value =
                ExpressionRules(context).pack_expansion(one.expansion, *value);
        }
        if (value && one.designation)
            value = designated_clause(one, *value);
        if (value) {
            clauses.append(*value);
            continue;
        }
        if (context.is_trapping())
            return value.failure();
        failures.add(value);
    }
    if (failures)
        return failures.failed();
    return new (context) BracedListNode(list, clauses);
}

Analysed<Expression> InitializationRules::list_initialize(Type destination,
                                                          BracedInitList list,
                                                          bool copy)
{
    if (auto array = embedded_array(destination, list))
        return *array;
    auto analysed = braced_list(list);
    if (!analysed)
        return analysed.failure();
    /* (a scalar's elements too many: clang at the variable's name) */
    if (entity.kind == InitializedEntity::Kind::Variable &&
        destination.is_scalar() && !destination.as_complex() &&
        analysed->argument_count() > 1)
        return excess_elements(analysed->where());
    /* [ext:clang_source_location]: copy-list-initialization names the
       brace's place */
    Restore<Optional<Location>> constructed(context.within.constructed_at);
    if (copy)
        context.within.constructed_at = analysed->where();
    return list_initialize(destination, *analysed, copy);
}

/* [dcl.init.list]/5, [support.initlist]: E, when `type` is a
   specialization std::initializer_list<E> */
Optional<Type> InitializationRules::initializer_list_element(Type type) const
{
    auto c = type.as_class();
    if (!c)
        return none_value;
    auto specialization = c->specialization();
    if (!specialization || specialization->argument_count() != 1 ||
        specialization->argument(0).kind != TemplateArgumentKind::Type ||
        !is_initializer_list(specialization->of()))
        return none_value;
    return specialization->argument_type(0);
}

/* whether `of` is the class template std::initializer_list */
bool InitializationRules::is_initializer_list(Template of) const
{
    size_t length = 0;
    const char *spelled = context.spelling(of.name(), &length);
    if (length != 16 || memcmp(spelled, "initializer_list", 16) != 0)
        return false;
    /* (std's, or an inline namespace's of std) */
    Scope region = of.scope();
    while (auto owner = region.owner()) {
        auto in = owner->as_namespace();
        if (!in)
            return false;
        if (in->is_std())
            return true;
        if (!in->is_inline())
            return false;
        region = owner->scope();
    }
    return false;
}

void InitializationRules::written_object(Expression made)
{
    if (!initializer_list_element(made.type()))
        context.mark_written_object(made);
}

/* [temp.dep.expr]: a list-initialization made at instantiation; the current
   instantiation's too where it cannot be made yet, incomplete, a default
   member initializer of its still to be written or of a dependent base, whose
   constructors it may inherit; and an aggregate's ([temp.dep.type]/9), whose
   array of N elements takes as many clauses as N is */
bool InitializationRules::list_awaits_instantiation(Type destination,
                                                    Expression list)
{
    auto later = destination.as_class();
    auto element = destination.element_type().as_class();
    /* (by a constructor of the class, or a conversion function to another
       type) */
    bool by_conversion = false;
    bool constructed = later && !destination.is_dependent() &&
                       destination.is_complete() && !later->is_aggregate();
    if (!later || constructed)
        for (Expression clause : list.arguments())
            by_conversion = by_conversion ||
                            ExpressionRules(context).converts_at_instantiation(
                                clause.type(), destination);
    /* (`return {};` of the current instantiation's reference, which clang
       leaves to the instantiation as it names the class) */
    if (auto reference = destination.as_reference())
        if (auto referred = reference->referred().as_class();
            referred && Declaration(*referred).is_pattern())
            return true;
    return destination.is_dependent() || by_conversion ||
           list.is_type_dependent() ||
           (later && Declaration(*later).is_pattern() &&
            (!destination.is_complete() || awaits_initializer(*later) ||
             later->dependent_base_count() != 0)) ||
           (element && Declaration(*element).is_pattern() &&
            element->is_aggregate());
}

Expression InitializationRules::dependent_list(Type destination,
                                               Expression list, bool copy)
{
    DependentForm form = DependentForm::Construct;
    auto op = static_cast<uint8_t>(DependentConstruct::Braced);
    if (entity.kind == InitializedEntity::Kind::Base)
        op = static_cast<uint8_t>(DependentConstruct::BracedSubobject);
    if (copy) {
        form = DependentForm::Initialize;
        op = static_cast<uint8_t>(entity.kind);
    }
    return ExpressionRules(context).made_dependent(
        list.where(), form, op, CheckedSpan<const Expression>(&list, 1),
        destination);
}

/* /3.2, /3.4: an object of the aggregate class `c`; `single`: the list's one
   element, neither designated nor a list */
Analysed<Expression> InitializationRules::aggregate_list_initialize(
    Type destination, Class c, Expression list, Optional<Expression> single,
    bool designated, bool copy)
{
    /* /3.2: "If T is an aggregate class and the initializer list has a
       single element of type cv U, where U is T or a class derived
       from T, the object is initialized from that element (by
       copy-initialization for copy-list-initialization, or by
       direct-initialization for direct-list-initialization)." */
    if (single && (context.unqualified(single->type()) == Type::of_class(c) ||
                   derived_to_base(single->type(), Type::of_class(c)))) {
        /* (a volatile object's: constructors are considered, and clang
           initializes the aggregate by parentheses from it) */
        if (!copy && single->type().is_volatile()) {
            ScratchFrame<Expression> one(context.scratch);
            one.append(*single);
            Restore<bool> directly(direct, true);
            return construct(entity.written, list.where(), c, one);
        }
        auto made = copy_initialize(destination, *single);
        /* ([impl.clang]: {b ? T{x} : T{y}} is as T{b ? T{x} : T{y}}, and
           {T(x)} as T{T(x)}) */
        if (made && (made->kind() == ExpressionKind::Conditional ||
                     made->kind() == ExpressionKind::Aggregate))
            written_object(*made);
        return made;
    }
    /* (a library's initializer_list that is an aggregate: [impl.clang]
       /3.6 all the same) */
    if (auto element = initializer_list_element(destination);
        element && !designated && list.argument_count() > 0)
        return initializer_list_object(c, *element, list);
    /* /3.4: "Otherwise, if T is an aggregate, aggregate initialization
       is performed ([dcl.init.aggr])." */
    if (entity.kind == InitializedEntity::Kind::Temporary)
        if (Checked checked = object_made(entity_place(list), c); !checked)
            return checked.failure();
    /* ([class.dtor]/15: a parameter's destructor is potentially invoked, and
       the call was resolved before the class was complete; of a default
       argument, by the calls that use it) */
    bool parameter =
        entity.kind == InitializedEntity::Kind::Argument ||
        entity.kind == InitializedEntity::Kind::ConstructorArgument;
    if (parameter && !context.within.unevaluated)
        context.mark_constructed(c, entity_place(list));
    ListCursor cursor{.list = list};
    return aggregate_class(c, cursor, false);
}

/* /3.8, /3.9, /3.12: an object of no class, array, reference or vector type
   from a list with elements; `single` as above */
Analysed<Expression> InitializationRules::scalar_list_initialize(
    Type destination, Expression list, Optional<Expression> single, bool copy)
{
    /* /3.12: "Otherwise, the program is ill-formed." */
    if (list.argument_count() != 1)
        return context.ill_formed(list.where(), "dcl.init.list",
                                  "excess elements in scalar initializer");
    /* [impl.clang]: `int i = {{1}}` is a warning, no conversion of an
       overload's argument and a substitution failure */
    if (!single) {
        Expression inner = list.argument(0);
        static constexpr const char *message =
            "too many braces around scalar initializer";
        if (context.errors_trapped())
            return context.ill_formed(inner.where(), "dcl.init.list", message);
        context.extension_warning(inner.where(),
                                  "many-braces-around-scalar-init", message);
        return list_initialize(destination, inner, copy);
    }
    /* /3.8: "Otherwise, if T is an enumeration with a fixed underlying type
       ([dcl.enum]), the initializer-list has a single element v, and the
       initialization is direct-list-initialization, the object is
       initialized with the value T(v) ([expr.type.conv]); if a narrowing
       conversion is required to convert v to the underlying type of T,
       the program is ill-formed." */
    if (auto enumeration = destination.as_enumeration();
        enumeration && !copy && enumeration->has_fixed_underlying_type() &&
        single->type().is_arithmetic()) {
        auto value = pointer_value(*single);
        if (!value)
            return value.failure();
        Type underlying = Type::fundamental(destination.representation());
        if (Checked checked = check_narrowing(underlying, *value); !checked)
            return checked.failure();
        return ExpressionRules(context).explicit_conversion(
            single->where(), destination, *single, WrittenCast::Functional);
    }
    /* /3.9: "Otherwise, if the initializer list has a single element of
       type E and either T is not a reference type or its referenced type
       is reference-related to E, the object or reference is initialized
       from that element ...; if a narrowing conversion (see below) is
       required to convert the element to T, the program is ill-formed." */
    /* (direct-initialization of a direct-list-initialization: an explicit
       conversion function converts too) */
    Restore<bool> directly(direct, !copy);
    return list_element(destination, *single);
}

/* /3: "List-initialization of an object or reference of type T is defined
   as follows" */
Analysed<Expression> InitializationRules::list_initialize(Type destination,
                                                          Expression list,
                                                          bool copy)
{
    if (destination.as_deduced_class()) {
        ClassDeduction::Form form = ClassDeduction::Form::List;
        if (copy)
            form = ClassDeduction::Form::CopyList;
        auto deduced = ClassDeduction(context).deduced(
            destination, entity_place(list), list, form);
        if (!deduced)
            return deduced.failure();
        if (!deduced->as_deduced_class())
            return list_initialize(*deduced, list, copy);
    }
    /* [impl.clang]: an _Atomic object takes no braced-init-list, but one of a
       class type a list of an object of that class or one derived from it */
    if (auto atomic = destination.as_atomic();
        atomic && atomic->value().as_class() && list.argument_count() == 1) {
        Expression object = list.argument(0);
        if (auto c = object.type().as_class();
            c && object.kind() != ExpressionKind::BracedList &&
            object.kind() != ExpressionKind::Designated &&
            (*c == *atomic->value().as_class() ||
             c->derives_from(*atomic->value().as_class())))
            return copy_initialize(destination, object);
    }
    if (destination.as_atomic() && !destination.is_dependent())
        return context.ill_formed(list.where(), "ext:clang_atomic",
                                  "illegal initializer type '{}'",
                                  destination.unqualified());
    /* [temp.inst]/2: an object of the class is initialized */
    if (Checked made = complete(destination); !made)
        return made.failure();
    if (list_awaits_instantiation(destination, list))
        return dependent_list(destination, list, copy);
    uint32_t count = list.argument_count();
    auto c = destination.as_class();
    if (c && !destination.is_complete())
        return context.not_yet(list.where(), "dcl.init.list",
                               "list-initialization of an incomplete class");
    Optional<Expression> single;
    bool designated = false;
    for (Expression clause : list.arguments())
        designated = designated || clause.kind() == ExpressionKind::Designated;
    if (count == 1 && !designated &&
        list.argument(0).kind() != ExpressionKind::BracedList)
        single = list.argument(0);
    if (destination.as_reference())
        return reference_list_initialize(destination, list, single, copy);
    if (c && c->is_aggregate())
        return aggregate_list_initialize(destination, *c, list, single,
                                         designated, copy);
    if (destination.as_array()) {
        /* /3.3: "Otherwise, if T is a character array and the initializer
           list has a single element that is an appropriately-typed string
           literal ([dcl.init.string]), initialization is performed as
           described in that section." */
        if (single && initializes_from_string(destination, *single))
            return string_initialize(destination, *single);
        ListCursor cursor{.list = list};
        return aggregate_array(destination, cursor, false);
    }
    /* /3.1: "If the braced-init-list contains a
       designated-initializer-list, T shall be an aggregate class." */
    if (designated)
        return context.ill_formed(
            list.argument(0).where(), "dcl.init.list",
            "initialization of non-aggregate type '{}' with a designated "
            "initializer list",
            destination);
    if (c) {
        /* /3.5: "Otherwise, if the initializer list has no elements and T
           is a class type with a default constructor, the object is
           value-initialized."; /3.6: "Otherwise, if T is a specialization
           of std::initializer_list<E>, the object is constructed as
           described below." */
        if (!context.has(LanguageFeature::ListInitialization))
            return context.ill_formed(list.where(), "dcl.init.aggr",
                                      "non-aggregate type '{}' cannot be "
                                      "initialized with an initializer list",
                                      destination);
        if (auto element = initializer_list_element(destination))
            return initializer_list_object(*c, *element, list);
        return class_list_initialize(*c, list, copy);
    }
    /* [ext:gnu_complex]: two elements are the real and imaginary parts */
    if (destination.as_complex() && count == 2)
        return complex_parts(destination, list);
    if (destination.as_vector() && count > 0) {
        ListCursor cursor{.list = list};
        return vector_lanes(destination, cursor, false);
    }
    /* /3.11: "Otherwise, if the initializer list has no elements, the
       object is value-initialized." */
    if (count == 0)
        return value_initialize(destination, list.where());
    return scalar_list_initialize(destination, list, single, copy);
}

/* /3.9 of a reference, and /3.10: "Otherwise, if T is a reference type, a
   prvalue of the type referenced by T is generated.  The prvalue
   initializes its result object by copy-list-initialization.  The prvalue
   is then used to direct-initialize the reference." */
Analysed<Expression> InitializationRules::reference_list_initialize(
    Type destination, Expression list, Optional<Expression> single, bool copy)
{
    ReferenceType reference = *destination.as_reference();
    Type referred = reference.referred();
    if (single && single->kind() == ExpressionKind::OverloadSet)
        return copy_initialize(destination, *single);
    if (single) {
        Type from = single->type();
        /* (a function's list is of the function, or of its overload set) */
        bool related =
            referred.as_function_type() ||
            context.unqualified(referred) == context.unqualified(from) ||
            derived_to_base(from, referred);
        /* [dcl.init.ref]/4: reference-related to an array of known bound,
           similar types ([conv.qual]/2) */
        auto unbounded = referred.as_array();
        auto bounded = from.as_array();
        related = related || (referred.is_array_of_unknown_bound() && bounded &&
                              context.unqualified(unbounded->element()) ==
                                  context.unqualified(bounded->element()));
        if (related)
            return bind_reference(reference, *single);
    }
    if (reference.is_lvalue() && !referred.is_const())
        return context.ill_formed(list.where(), "dcl.init.list",
                                  "non-const lvalue reference to type '{}' "
                                  "cannot bind to an initializer list "
                                  "temporary",
                                  referred);
    /* [impl.clang]: the temporary of a direct-list-initialized reference
       is direct-list-initialized: an explicit constructor or conversion
       function makes it */
    auto value = list_initialize(referred, list, copy);
    if (!value)
        return value.failure();
    /* (an array of unknown bound: of the list's elements) */
    if (referred.as_array())
        referred = value->type();
    if (!value->is_prvalue())
        return *value;
    return new (context) Materialize(*value, referred);
}

/* [dcl.init.list]/5: "An object of type std::initializer_list<E> is
   constructed from an initializer list as if the implementation generated
   and materialized ([conv.rval]) a prvalue of type "array of N const E",
   where N is the number of elements in the initializer list.  Each element
   of that array is copy-initialized with the corresponding element of the
   initializer list, and the std::initializer_list<E> object is constructed
   to refer to that array."  The object is modelled as the initialization
   of the library class's two members ([support.initlist]: a pointer and a
   length, or, as Microsoft's, two pointers) */
Analysed<Expression>
InitializationRules::initializer_list_object(Class c, Type element,
                                             Expression list)
{
    Location at = list.where();
    ScratchFrame<Declaration> members(context.scratch);
    for (Declaration d : c.members())
        if (d.as_data_member())
            members.append(d);
    Optional<PointerType> begin;
    if (members.size() == 2)
        begin = members[0].as_data_member()->type().as_pointer();
    bool modelled =
        begin && begin->pointee().is_const() &&
        context.unqualified(begin->pointee()) == context.unqualified(element);
    Type length = Type::fundamental(context.size_type());
    if (modelled) {
        Type second = members[1].as_data_member()->type();
        if (second.is_integral())
            length = second.unqualified();
        else
            modelled = second.unqualified() ==
                       members[0].as_data_member()->type().unqualified();
    }
    /* [impl.clang] */
    if (!modelled)
        return context.ill_formed(
            Declaration(c).where(), "support.initlist",
            "'{}' layout not recognized. Must be a non-polymorphic class type "
            "with no bases and two fields: a 'const E *' and either another "
            "'const E *' or a 'std::size_t'",
            Type::of_class(c));
    uint32_t count = list.argument_count();
    ScratchFrame<Expression> elements(context.scratch);
    Failures failures;
    for (uint32_t i = 0; i < count; i++) {
        Analysed<Expression> value = element_from(element, list.argument(i));
        if (!value) {
            failures.add(value);
            if (!goes_on(value.failure()))
                return failures.failed();
            continue;
        }
        elements.append(*value);
    }
    if (failures)
        return failures.failed();
    ScratchFrame<Expression> listed(context.scratch);
    Type pointer = begin->type().unqualified();
    if (count == 0) {
        auto null = value_initialize(pointer, at);
        if (!null)
            return null.failure();
        listed.append(*null);
    } else {
        Type array = context.array_of(
            context.qualified(element, {.const_ = true}), count);
        Expression made =
            new (context) ArrayInitialization(at, array, elements);
        listed.append(new (context) ConversionExpression(
            new (context) Materialize(made), pointer,
            ConversionKind::BackingArray));
    }
    listed.append(new (context) LiteralExpression(at, length, count,
                                                  LiteralCategory::Integer));
    return new (context) AggregateInitialization(at, c, listed);
}

/* [temp.res]/8, [temp.dep.constexpr]: whether /7's answer for `source`
   waits for the template arguments, which decide its value.  (A floating
   value to an integer type narrows whatever it is.) */
bool InitializationRules::narrowing_waits(Type destination, Expression source)
{
    Type from = source.type().unqualified();
    Type to = destination.unqualified();
    return (from.is_arithmetic() || from.as_enumeration()) &&
           to.is_arithmetic() && from != to &&
           !(from.is_floating_point() && to.is_integral()) &&
           source.is_value_dependent();
}

/* the list-initialization of `destination` from `value` alone, made in each
   specialization */
Analysed<Expression> InitializationRules::initialize_later(Type destination,
                                                           Expression value)
{
    ScratchFrame<Expression> alone(context.scratch);
    alone.append(value);
    Expression list = new (context) BracedListNode(value.where(), alone);
    return ExpressionRules(context).made_dependent(
        value.where(), DependentForm::Initialize,
        static_cast<uint8_t>(entity.kind),
        CheckedSpan<const Expression>(&list, 1), destination);
}

/* [dcl.init.list]/3: each element's */
Analysed<Expression> InitializationRules::element_from(Type element,
                                                       Expression clause)
{
    if (clause.kind() == ExpressionKind::BracedList)
        return list_initialize(element, clause, true);
    return list_element(element, clause);
}

/* [expr.new]/22: a new array of `element`, of `bound` elements where that
   is a constant, initialized from `clauses`, a braced-init-list's or
   (`braced` false) a parenthesized one's: an ArrayInitialization of the
   elements given, then the initializer of each element after them */
Analysed<Expression>
InitializationRules::new_array_list(Type element, Optional<uint64_t> bound,
                                    const ScratchFrame<Expression> &clauses,
                                    bool braced, Location at)
{
    Type array = context.array_of(element, bound);
    Analysed<Expression> made(Failed{Failure::Diagnosed});
    if (braced)
        made = list_initialize(
            array, Expression(new (context) BracedListNode(at, clauses)),
            false);
    else
        made = direct_initialize(array, at, clauses);
    if (!made)
        return made;
    /* (a string literal initializes the elements it has, the others zero)
     */
    if (made->kind() != ExpressionKind::Aggregate) {
        if (bound)
            return made;
        ScratchFrame<Expression> elements(context.scratch);
        elements.append(*made);
        auto rest = value_initialize(element, at);
        if (!rest)
            return rest.failure();
        elements.append(*rest);
        return Expression(new (context) ArrayInitialization(
            at, context.array_of(element, elements.size()), elements));
    }
    if (bound)
        return made;
    /* (no bound: the elements the clauses initialize, then the others', each
       copy-initialized from an empty initializer list) */
    ScratchFrame<Expression> elements(context.scratch);
    for (Expression given : made->arguments())
        elements.append(given);
    auto rest = empty_list_initialize(element, at);
    if (!rest)
        return rest.failure();
    elements.append(*rest);
    return Expression(new (context) ArrayInitialization(
        at, context.array_of(element, elements.size()), elements, !braced));
}

/* [ext:gnu_complex]: _Complex T{a, b}: the parts, of real type, each as a
   list's single element of type T */
Analysed<Expression> InitializationRules::complex_parts(Type destination,
                                                        Expression list)
{
    Type part = destination.as_complex()->part();
    ScratchFrame<Expression> parts(context.scratch);
    for (Expression clause : list.arguments()) {
        if (clause.kind() == ExpressionKind::BracedList ||
            clause.kind() == ExpressionKind::Designated ||
            clause.type().as_class())
            return context.not_yet(clause.where(), "ext:gnu_complex",
                                   "this part of a complex value's list");
        if (clause.type().as_complex())
            return context.ill_formed(
                clause.where(), "ext:gnu_complex",
                "a complex value's list of two takes real parts, not '{}'",
                clause.type());
        auto value = list_element(part, clause);
        if (!value)
            return value.failure();
        parts.append(*value);
    }
    return Expression(new (context) ComplexInitialization(
        list.where(), destination.unqualified(), parts));
}

/* /3.9: an object from a list's single element, narrowing checked */
Analysed<Expression> InitializationRules::list_element(Type destination,
                                                       Expression value)
{
    if (destination.as_reference())
        return copy_initialize(destination, value);
    Type source = value.type();
    if (source.is_arithmetic() || source.is_enumeration() ||
        source.as_pointer() || source.as_member_pointer() ||
        source.as_array() || source.as_function_type() || source.as_complex()) {
        auto converted = pointer_value(value);
        if (!converted)
            return converted.failure();
        if (context.may_depend() && narrowing_waits(destination, *converted))
            return initialize_later(destination, value);
        auto checked = check_narrowing(destination, *converted);
        if (!checked)
            return checked.failure();
    }
    /* (/7: of a class, the conversion of what its conversion function
       yields) */
    Restore<bool> listed(narrowing_checked, true);
    return copy_initialize(destination, value);
}

} // namespace cplusplus::sema

} // extern "C++"
