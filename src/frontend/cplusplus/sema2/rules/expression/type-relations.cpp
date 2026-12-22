/*
 * type-relations.cpp: [meta.unary.prop] is_constructible, is_assignable
 * and their forms, [meta.rel] is_base_of, is_convertible,
 * is_layout_compatible and is_pointer_interconvertible_base_of, as
 * [ext:clang_type_traits] asks them.  The first three groups are sema2's
 * own initialization and assignment of stand-in operands (declval), its
 * errors trapped; what the analysis refuses, the trait refuses.
 */
#include "expressions.h"
#include "../../context/expression-nodes.h"
#include "../../context/restore.h"
#include "../class/special-members.h"
#include "../initialization/initialization.h"
#include "../template/templates.h"

namespace cplusplus::sema2
{

namespace
{

/* [basic.type.qualifier]/3: an array's cv-qualifiers are its elements',
   so it is its own unqualified type here */
Type unqualified(Type t)
{
    if (t.as_array())
        return t;
    return t.unqualified();
}

/* [meta.trans.other] declval<T>(): an operand of T&&, a leaf */
Expression declared_value(Context &context, Location at, Type t)
{
    ValueCategory category = ValueCategory::Xvalue;
    if (auto reference = t.as_reference()) {
        if (reference->is_lvalue())
            category = ValueCategory::Lvalue;
        t = reference->referred();
    } else if (t.as_function_type()) {
        category = ValueCategory::Lvalue;
    }
    return {new (context) DeclaredValue(at, t, category)};
}

/* [meta.unary.prop]/9: "the expression is well-formed": none, when the
   analysis of it reports an error; a refusal is no answer, and stays one */
template <typename Analyse>
Analysed<Optional<Expression>> well_formed(Context &context, Analyse analyse)
{
    Restore<uint32_t> operand_of(context.unevaluated, context.unevaluated + 1);
    Diagnostics::Trap trap(context);
    uint32_t refused = context.refusals();
    Analysed<Expression> made = analyse();
    if (trap.sprung() && context.refusals() == refused)
        return Optional<Expression>(none_value);
    if (!made)
        return made.failure();
    return Optional<Expression>(*made);
}

/* a stand-in's initialization: a diagnostic of it (trapped) names no
   syntax, only `at` */
InitializationRules hypothetical(Context &context, Location at)
{
    return {
        context,
        {.kind = InitializedEntity::Kind::Return, .written = {}, .place = at}};
}

/* [class.prop]: no function is called that is not trivial */
bool calls_only_trivial(Expression e)
{
    uint32_t calls = 0;
    switch (e.kind()) {
    case ExpressionKind::Call:
    case ExpressionKind::MemberCall:
    case ExpressionKind::IndirectCall:
    case ExpressionKind::Construct:
        return false;
    case ExpressionKind::ValueInitialize:
        return e.type().as_class()->has_trivial_default_constructor();
    default:
        break;
    }
    for (Expression operand : e.operands())
        calls += static_cast<uint32_t>(!calls_only_trivial(operand));
    return calls == 0;
}

} // namespace

/* [class.dtor]/7, [except.spec]/8: the declared destructor's access and
   exception specification; an implicit one's are its subobjects' (a
   private one of theirs deletes it) */
Destruction destruction(Context &context, Class c)
{
    Destruction found;
    auto subobject = [&](Class inner, bool base) {
        Destruction of = destruction(context, inner);
        auto declared = inner.destructor();
        bool usable = of.public_ || inner.is_friend(c) ||
                      (base && declared &&
                       declared->member_access() == MemberAccess::Protected);
        found.subobject_deleted =
            found.subobject_deleted || of.subobject_deleted || !usable;
        found.nothrow = found.nothrow && of.nothrow;
        if (!found.unknown)
            found.unknown = of.unknown;
    };
    for (BaseClass base : c.bases())
        subobject(base.base, true);
    for (Declaration d : c.members())
        if (auto member = d.as_data_member())
            if (auto inner = member->element_type().as_class())
                subobject(*inner, false);
    if (auto declared = c.destructor()) {
        found.public_ = declared->member_access() == MemberAccess::Public;
        if (declared->parameters().noexcept_written()) {
            /* [except.spec]/13.5 (a failure is in the state) */
            (void)TemplateRules(context).exception_needed(*declared);
            ParameterList list = declared->parameters();
            found.unknown = none_value;
            if (list.exception_state() == ExceptionState::Known)
                found.nothrow = list.non_throwing();
            else
                found.unknown = *declared;
        }
    }
    return found;
}

/* [dcl.init]/16, direct-initialization of a T from declval<Args>()...:
   none when ill-formed */
Analysed<Optional<Expression>>
ExpressionRules::direct_initialization(Location at,
                                       CheckedSpan<const Type> types)
{
    Type destination = types[0];
    uint32_t given = types.size() - 1;
    for (uint32_t i = 1; i <= given; i++)
        if (types[i].is_void())
            return Optional<Expression>(none_value);
    if (destination.is_void() || destination.as_function_type())
        return Optional<Expression>(none_value);
    InitializationRules initialization = hypothetical(context, at);
    if (auto array = destination.as_array()) {
        if (!array->has_bound())
            return Optional<Expression>(none_value);
        if (given != 0)
            return context.not_yet(at, "dcl.init",
                                   "a parenthesized initializer of an array");
        std::array<Type, 1> element = {array->element()};
        return direct_initialization(at, {element.data(), element.size()});
    }
    auto c = destination.as_class();
    ScratchFrame<Expression> arguments(context.scratch);
    for (uint32_t i = 1; i <= given; i++)
        arguments.append(declared_value(context, at, types[i]));
    if (c)
        return well_formed(context, [&]() -> Analysed<Expression> {
            /* (a copy of its own class or a derived one's object) */
            if (arguments.size() == 1 && arguments[0].type().as_class() &&
                !c->has_constructors())
                return initialization.copy_initialize(unqualified(destination),
                                                      arguments[0]);
            return initialization.construct(SyntaxElement{}, at, *c, arguments);
        });
    if (given > 1 || (given == 0 && destination.as_reference()))
        return Optional<Expression>(none_value);
    if (given == 0)
        return Optional<Expression>(Expression(new (context) LiteralExpression(
            at, Type::fundamental(FundamentalType::Int), 0,
            LiteralCategory::Integer)));
    /* [conv.bool]/1: direct-initialization alone converts nullptr_t */
    if (destination.unqualified() == Type::fundamental(FundamentalType::Bool) &&
        arguments[0].type().fundamental_type() == FundamentalType::StdNullptrT)
        return Optional<Expression>(arguments[0]);
    return well_formed(context, [&] {
        return initialization.copy_initialize(destination, arguments[0]);
    });
}

/* [meta.unary.prop] is_assignable: declval<T>() = declval<U>() */
Analysed<Optional<Expression>>
ExpressionRules::assignment_of(Location at, Type to, Type from)
{
    if (to.is_void() || from.is_void())
        return Optional<Expression>(none_value);
    Expression left = declared_value(context, at, to);
    Expression right = declared_value(context, at, from);
    Type type = left.type();
    if (auto c = type.as_class()) {
        DeclaredAssignments declared =
            SpecialMemberRules::declared_assignments(*c);
        if (declared.any != 0 || declared.defaulted != 0)
            return context.not_yet(at, "over.match.oper",
                                   "a trait of a declared assignment "
                                   "operator");
        if (!left.is_lvalue() || type.is_const())
            return context.not_yet(at, "over.match.oper",
                                   "an assignment to a const object or an "
                                   "rvalue of class type");
        return well_formed(context,
                           [&] { return class_assignment(at, left, right); });
    }
    if (!left.is_lvalue() || type.is_const() || type.as_array() ||
        type.as_function_type())
        return Optional<Expression>(none_value);
    return well_formed(context, [&] {
        return hypothetical(context, at)
            .copy_initialize(type.unqualified(), right);
    });
}

/* [meta.rel]/5 is_convertible: To test() { return declval<From>(); } */
Analysed<Optional<Expression>>
ExpressionRules::conversion_of(Location at, Type from, Type to)
{
    if (to.as_array() || to.as_function_type())
        return Optional<Expression>(none_value);
    if (from.is_void() || to.is_void()) {
        if (from.is_void() && to.is_void())
            return Optional<Expression>(declared_value(context, at, to));
        return Optional<Expression>(none_value);
    }
    Expression value = declared_value(context, at, from);
    return well_formed(context, [&] {
        return hypothetical(context, at).copy_initialize(to, value);
    });
}

/* [class.mem]/23, [dcl.enum]/9: layout-compatible types */
Analysed<bool> ExpressionRules::layout_compatible(Location at, Type a, Type b)
{
    /* (arrays: the same bounds of the same type but for cv-qualifiers) */
    bool array = false;
    while (a.as_array() && b.as_array()) {
        auto x = *a.as_array();
        auto y = *b.as_array();
        if (x.has_bound() != y.has_bound() ||
            (x.has_bound() && x.bound() != y.bound()))
            return false;
        a = x.element();
        b = y.element();
        array = true;
    }
    if (a.as_array() || b.as_array())
        return false;
    a = a.unqualified();
    b = b.unqualified();
    if (array)
        return a == b;
    if (a == b)
        return true;
    if (a.is_enumeration() && b.is_enumeration())
        return a.representation() == b.representation();
    auto x = a.as_class();
    auto y = b.as_class();
    if (!x || !y || !x->is_standard_layout() || !y->is_standard_layout())
        return false;
    if (x->key() == ClassKey::Union || y->key() == ClassKey::Union ||
        !x->bases().empty() || !y->bases().empty())
        return context.not_yet(at, "class.mem",
                               "the layout compatibility of unions or of "
                               "classes with bases");
    ScratchFrame<DataMember> left(context.scratch);
    for (Declaration d : x->members())
        if (auto member = d.as_data_member())
            left.append(*member);
    uint32_t i = 0;
    for (Declaration d : y->members()) {
        auto member = d.as_data_member();
        if (!member)
            continue;
        if (i == left.size() || left[i].bit_width() != member->bit_width())
            return false;
        auto same = layout_compatible(at, left[i++].type(), member->type());
        if (!same || !*same)
            return same;
    }
    return i == left.size();
}

/* [ext:clang_type_traits]: the trait's answer for `types`, each class of
   which it reads complete */
Analysed<bool> ExpressionRules::type_relation(Location at, TypeTraitKind trait,
                                              CheckedSpan<const Type> types)
{
    auto complete = [&](Type t) -> Checked {
        while (auto array = t.as_array())
            t = array->element();
        auto c = t.unqualified().as_class();
        if (!c)
            return done;
        if (Checked made = TemplateRules(context).complete(*c); !made)
            return made;
        if (!t.unqualified().is_complete())
            return context.ill_formed(
                at, "ext:clang_type_traits",
                "incomplete type '{}' used in type trait expression", t);
        return done;
    };
    switch (trait) {
    case TypeTraitKind::IsBaseOf:
    case TypeTraitKind::IsPointerInterconvertibleBaseOf: {
        auto base = unqualified(types[0]).as_class();
        auto derived = unqualified(types[1]).as_class();
        if (!base || !derived || base->key() == ClassKey::Union ||
            derived->key() == ClassKey::Union)
            return false;
        if (unqualified(types[0]) == unqualified(types[1]))
            return true;
        if (Checked made = complete(types[1]); !made)
            return made.failure();
        /* [basic.compound]/4: of a standard-layout class, any base
           subobject */
        return derived->derives_from(*base) &&
               (trait == TypeTraitKind::IsBaseOf ||
                derived->is_standard_layout());
    }
    default:
        break;
    }
    for (Type t : types)
        if (Checked made = complete(t); !made)
            return made.failure();
    if (trait == TypeTraitKind::IsLayoutCompatible)
        return layout_compatible(at, types[0], types[1]);
    Analysed<Optional<Expression>> made = Optional<Expression>(none_value);
    bool trivially = false;
    bool nothrow = false;
    switch (trait) {
    case TypeTraitKind::IsTriviallyConstructible:
        trivially = true;
        made = direct_initialization(at, types);
        break;
    case TypeTraitKind::IsNothrowConstructible:
        nothrow = true;
        made = direct_initialization(at, types);
        break;
    case TypeTraitKind::IsConstructible:
        made = direct_initialization(at, types);
        break;
    case TypeTraitKind::IsTriviallyAssignable:
        trivially = true;
        made = assignment_of(at, types[0], types[1]);
        break;
    case TypeTraitKind::IsNothrowAssignable:
        nothrow = true;
        made = assignment_of(at, types[0], types[1]);
        break;
    case TypeTraitKind::IsAssignable:
        made = assignment_of(at, types[0], types[1]);
        break;
    case TypeTraitKind::IsNothrowConvertible:
        nothrow = true;
        made = conversion_of(at, types[0], types[1]);
        break;
    default:
        made = conversion_of(at, types[0], types[1]);
        break;
    }
    if (!made)
        return made.failure();
    Optional<Expression> expression = *made;
    if (!expression)
        return false;
    if (trivially && !calls_only_trivial(*expression))
        return false;
    if (nothrow) {
        auto throwing = potentially_throwing(*expression);
        if (!throwing)
            return throwing.failure();
        if (*throwing)
            return false;
    }
    /* ([impl.clang]: an object the initialization makes is destroyed; an
       assigned one and a reference's referent are not) */
    if (trait != TypeTraitKind::IsConstructible &&
        trait != TypeTraitKind::IsTriviallyConstructible &&
        trait != TypeTraitKind::IsNothrowConstructible &&
        trait != TypeTraitKind::IsConvertible &&
        trait != TypeTraitKind::IsNothrowConvertible)
        return true;
    Type object = types[0];
    if (trait == TypeTraitKind::IsConvertible ||
        trait == TypeTraitKind::IsNothrowConvertible)
        object = types[1];
    while (auto array = object.as_array())
        object = array->element();
    auto c = object.as_class();
    if (!c)
        return true;
    Destruction ended = destruction(context, *c);
    if (nothrow && ended.unknown)
        return exception_unknown(at, *ended.unknown);
    return ended.accessible() && (!nothrow || ended.nothrow) &&
           (!trivially || !c->has_nontrivial_destructor());
}

} // namespace cplusplus::sema2
