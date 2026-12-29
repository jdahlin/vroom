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
#include "../../context/well-formed.h"
#include "../class/class-completion.h"
#include "../class/special-members.h"
#include "../initialization/initialization.h"
#include "../overload/implicit-conversion-sequence.h"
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
        if (reference->is_lvalue() || reference->referred().as_function_type())
            category = ValueCategory::Lvalue;
        t = reference->referred();
    } else if (t.as_function_type()) {
        category = ValueCategory::Lvalue;
    }
    return {new (context) DeclaredValue(at, t, category)};
}

/* [meta.unary.prop]/9: well-formed or not, and "Access checking is performed
   as if in a context unrelated to" the types; of an unevaluated operand,
   declval's ([declval]) */
template <typename Analyse>
Analysed<Optional<Expression>> unrelated(Context &context, Analyse analyse)
{
    Scope global = context.scope();
    while (auto around = global.enclosing())
        global = *around;
    EnteredScope outside(context, global);
    OutsideFunction no_member(context);
    Deeper unevaluated(context.within.unevaluated);
    return well_formed(context, analyse);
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
        return !e.type().as_class() ||
               e.type().as_class()->has_trivial_default_constructor();
    default:
        break;
    }
    for (Expression operand : e.operands())
        calls += static_cast<uint32_t>(!calls_only_trivial(operand));
    return calls == 0;
}

} // namespace

/* [class.dtor]/7: the declared destructor's access; an implicit one's is its
   subobjects' (a private one of theirs deletes it) */
Destruction destruction(Class c)
{
    Destruction found;
    if (c.is_defined() && !c.has_restricted_destructor())
        return found;
    /* (a provided one is not deleted by them) */
    if (!c.provided_destructor()) {
        bool deleted = c.has_undestroyable_subobject();
        if (!c.is_defined())
            deleted = undestroyable_subobject(c);
        found.subobject_deleted = deleted || c.lacks_deallocation();
    }
    if (auto declared = c.destructor()) {
        found.public_ = declared->member_access() == MemberAccess::Public;
        found.subobject_deleted =
            found.subobject_deleted || declared->is_deleted();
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
        if (given != 0) {
            ScratchFrame<Expression> arguments(context.scratch);
            for (uint32_t i = 1; i <= given; i++)
                arguments.append(declared_value(context, at, types[i]));
            return unrelated(context, [&] {
                return initialization.direct_initialize(destination, at,
                                                        arguments);
            });
        }
        std::array<Type, 1> element = {array->element()};
        return direct_initialization(at, {element.data(), element.size()});
    }
    auto c = destination.as_class();
    ScratchFrame<Expression> arguments(context.scratch);
    for (uint32_t i = 1; i <= given; i++)
        arguments.append(declared_value(context, at, types[i]));
    initialization.direct = true;
    if (c)
        return unrelated(context, [&]() -> Analysed<Expression> {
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
    return unrelated(context, [&] {
        return initialization.direct_initialize(destination, at, arguments);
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
        /* [temp.inst]/2: overload resolution reads the class's members, also
           of one that only a reference names */
        if (Checked made = TemplateRules(context).complete(*c); !made)
            return made.failure();
        if (!type.is_complete())
            return Optional<Expression>(none_value);
        return unrelated(context,
                         [&] { return class_assignment(at, left, right); });
    }
    if (!left.is_lvalue() || type.is_const() || type.as_array() ||
        type.as_function_type())
        return Optional<Expression>(none_value);
    return unrelated(context, [&] {
        return hypothetical(context, at)
            .copy_initialize(type.unqualified(), right);
    });
}

/* (clang's words) */
void ExpressionRules::explain_assignment(Location at, Type to, Type from)
{
    Type type = to.without_reference();
    if (type.as_class()) {
        context.ill_formed(at, "over.match.viable", "no viable overloaded '='");
        if (!type.is_complete())
            context.note(at, "type '{}' is incomplete", type.unqualified());
    } else if (!to.as_reference() || !to.as_reference()->is_lvalue()) {
        context.ill_formed(at, "expr.ass", "expression is not assignable");
    } else if (type.is_const()) {
        context.ill_formed(at, "dcl.type.cv",
                           "read-only variable is not assignable");
    } else {
        context.ill_formed(at, "expr.ass",
                           "assigning to '{}' from incompatible type '{}'",
                           type, from.without_reference());
    }
}

/* [impl.clang]: __builtin_common_type's operand of a type that is no reference
   is a prvalue, not declval's xvalue: a class that cannot be moved has a
   common type with what converts to it */
static Expression common_operand(Context &context, Location at, Type t)
{
    if (t.as_reference() || t.as_function_type() || t.is_void())
        return declared_value(context, at, t);
    return {new (context) DeclaredValue(at, t, ValueCategory::Prvalue)};
}

Analysed<Optional<Type>> ExpressionRules::common_conditional(Location at,
                                                             Type a, Type b)
{
    if (a == b)
        return Optional<Type>(a);
    Expression condition =
        declared_value(context, at, Type::fundamental(FundamentalType::Bool));
    Expression first = common_operand(context, at, a);
    Expression second = common_operand(context, at, b);
    auto made = unrelated(context, [&]() -> Analysed<Expression> {
        return conditional_values(at, at, condition, first, second);
    });
    if (!made)
        return made.failure();
    if (!*made)
        return Optional<Type>(none_value);
    return Optional<Type>((*made)->type());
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
    return unrelated(context, [&] {
        return hypothetical(context, at).copy_initialize(to, value);
    });
}

bool ExpressionRules::may_convert(Location at, Type from, Type to)
{
    Expression value = declared_value(context, at, from);
    bool converts = true;
    /* (nothing the program depends on: it is asked about its analysis) */
    context.aside(true);
    auto judged = unrelated(context, [&]() -> Analysed<Expression> {
        auto sequence = ConversionSequenceRules(context).implicit(value, to);
        if (!sequence)
            return sequence.failure();
        converts = sequence->form != ConversionSequence::Form::Bad;
        return value;
    });
    context.aside(false);
    return converts || !judged || !*judged;
}

/* a non-static data member or an unnamed bit-field, as [class.mem]/22
   compares it */
struct LayoutField {
    Type type;
    uint32_t width = 0;
    uint32_t alignment = 0;
    bool bit_field = false;
    bool no_unique_address = false;
};

/* ... those of a standard-layout class: [class.prop]/3.6, all of one class,
   itself or a base */
static void members_with_bases(Class c, ScratchFrame<LayoutField> *members)
{
    for (BaseClass base : c.bases())
        members_with_bases(base.base, members);
    auto unnamed = c.first_unnamed_bit_field();
    auto unnamed_before = [&](Optional<DataMember> member) {
        while (unnamed) {
            auto after = unnamed;
            UnnamedBitField field = c.next_unnamed_bit_field(after);
            if (member && member->index().precedes(field.before))
                return;
            unnamed = after;
            members->append({.type = field.type,
                             .width = field.width,
                             .alignment = field.alignment,
                             .bit_field = true});
        }
    };
    for (Declaration d : c.members()) {
        auto member = d.as_data_member();
        if (!member)
            continue;
        unnamed_before(*member);
        SymbolAttributes asked = member->symbol_attributes();
        members->append({.type = member->type(),
                         .width = member->declared_bit_width(),
                         .alignment = asked.alignment,
                         .bit_field = member->bit_width() != 0,
                         .no_unique_address = asked.no_unique_address});
    }
    unnamed_before(none_value);
}

/* [class.mem]/23, [dcl.enum]/9: layout-compatible types */
Analysed<bool> ExpressionRules::layout_compatible(Location at, Type a, Type b)
{
    ComparedClasses compared;
    return layout_compatible(at, a, b, compared);
}

Analysed<bool> ExpressionRules::layout_compatible(Location at, Type a, Type b,
                                                  ComparedClasses &compared)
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
    if (auto known = kept_in(compared, {x->index(), y->index()}))
        return *known;
    auto found = classes_compatible(at, *x, *y, compared);
    if (found)
        compared.insert_or_assign({x->index(), y->index()}, *found);
    return found;
}

/* ... of two standard-layout classes */
Analysed<bool> ExpressionRules::classes_compatible(Location at, Class x,
                                                   Class y,
                                                   ComparedClasses &compared)
{
    bool unions = x.key() == ClassKey::Union;
    if (unions != (y.key() == ClassKey::Union))
        return false;
    ScratchFrame<LayoutField> left(context.scratch);
    members_with_bases(x, &left);
    ScratchFrame<LayoutField> right(context.scratch);
    members_with_bases(y, &right);
    if (left.size() != right.size())
        return false;
    for (uint32_t i = 0; i < left.size(); i++) {
        /* /24: "Two standard-layout unions are layout-compatible if they
           have the same number of non-static data members and corresponding
           non-static data members (in any order) have layout-compatible
           types": the first one left */
        uint32_t j = i;
        for (;; j++) {
            if (j == right.size() || (j > i && !unions))
                return false;
            auto same =
                members_compatible(at, left[i], right[j], unions, compared);
            if (!same)
                return same;
            if (*same)
                break;
        }
        for (; j > i; j--)
            right.set(j, right[j - 1]);
    }
    return true;
}

/* [class.mem]/22: "either both entities are declared with the
   no_unique_address attribute or neither is" ([impl.clang] neither, as
   CWG2759 has it, and with the same alignment-specifiers, as CWG2583, but of
   a union's) */
Analysed<bool> ExpressionRules::members_compatible(Location at,
                                                   const LayoutField &a,
                                                   const LayoutField &b,
                                                   bool unions,
                                                   ComparedClasses &compared)
{
    if (a.bit_field != b.bit_field || a.width != b.width)
        return false;
    if (a.no_unique_address || b.no_unique_address ||
        (!unions && a.alignment != b.alignment))
        return false;
    return layout_compatible(at, a.type, b.type, compared);
}

/* [meta.unary.prop] reference_constructs_from_temporary and
   reference_converts_from_temporary: "T is a reference type, and the
   initialization ... is well-formed and binds t to a temporary object
   whose lifetime is not extended", as `T t(E)` (`direct`) or `T t = E`, of a
   prvalue E where the source is no reference (LWG3819).  Asked directly where no user-defined
   conversion may take part: a source reference-related to the referred
   type ([dcl.init.ref]/4), and arithmetic types */
Analysed<bool> ExpressionRules::binds_temporary(Location at, Type to, Type from,
                                                bool direct)
{
    auto reference = to.as_reference();
    if (!reference)
        return false;
    Type target = reference->referred();
    /* (a function is an lvalue) */
    if (target.as_function_type())
        return false;
    Type source = from;
    if (auto given = from.as_reference())
        source = given->referred();
    /* [expr.type]/2: a scalar prvalue's type is cv-unqualified */
    else if (from.is_scalar())
        source = from.unqualified();
    /* [dcl.init.ref]/5.3: an rvalue reference and a const lvalue reference
       bind a temporary */
    bool takes_rvalue =
        !reference->is_lvalue() || (target.is_const() && !target.is_volatile());
    Type one = unqualified(target);
    Type other = unqualified(source);
    bool related = one == other;
    auto base = one.as_class();
    auto derived = other.as_class();
    if (base && derived && !related) {
        if (Checked made = TemplateRules(context).complete(*derived); !made)
            return made.failure();
        related = other.is_complete() && derived->derives_from(*base);
    }
    if (related) {
        bool qualified = (target.is_const() || !source.is_const()) &&
                         (target.is_volatile() || !source.is_volatile());
        if (from.as_reference() || !takes_rvalue || !qualified)
            return false;
        if (one == other)
            return true;
        /* bound to a base subobject: an ambiguous or inaccessible base
           makes the initialization ill-formed, as bind_to_base has it */
        OutsideFunction outside(context);
        Diagnostics::Trap trap(context);
        Checked may =
            InitializationRules(context).base_conversion(at, *derived, *base);
        if (!may && may.failure().why == Failure::Diagnosed && trap.sprung()) {
            trap.answered();
            return false;
        }
        if (!may)
            return may.failure();
        return true;
    }
    /* (of two types: `one == other` is related, above) */
    if (one.is_arithmetic() && other.is_arithmetic())
        return takes_rvalue;
    if (other.is_void())
        return false;
    /* a user-defined conversion: what the reference is bound to */
    Expression operand = declared_value(context, at, from);
    if (!from.as_reference() && !from.as_function_type())
        operand =
            new (context) DeclaredValue(at, source, ValueCategory::Prvalue);
    ScratchFrame<Expression> operands(context.scratch);
    operands.append(operand);
    auto made = unrelated(context, [&] {
        InitializationRules initialization = hypothetical(context, at);
        if (direct)
            return initialization.direct_initialize(to, at, operands);
        return initialization.copy_initialize(to, operand);
    });
    if (!made)
        return made.failure();
    if (!*made)
        return false;
    Expression bound = **made;
    while (bound.kind() == ExpressionKind::Conversion)
        bound = bound.operand();
    return bound.kind() == ExpressionKind::Materialize;
}

/* [ext:clang_type_traits]: the trait's answer for `types`, each class of
   which it reads complete */
Analysed<bool> ExpressionRules::type_relation(Location at, TypeTraitKind trait,
                                              CheckedSpan<const Type> types)
{
    bool converts = trait == TypeTraitKind::IsConvertible ||
                    trait == TypeTraitKind::IsNothrowConvertible;
    /* ("complete types, cv void, or arrays of unknown bound") */
    auto complete = [&](Type t) -> Checked {
        if (auto array = t.as_array(); array && !array->has_bound())
            return done;
        auto c = t.element_type().unqualified().as_class();
        if (!c)
            return done;
        if (Checked made = TemplateRules(context).complete(*c); !made)
            return made;
        /* ([impl.clang]: a conversion of or to one is tried like any) */
        if (converts || Type::of_class(*c).is_complete())
            return done;
        bool required = trait == TypeTraitKind::IsLayoutCompatible ||
                        trait == TypeTraitKind::IsVirtualBaseOf;
        const char *use = "used in type trait expression";
        if (required)
            use = "where a complete type is required";
        /* [impl.clang]: the first is an error in a template argument
           deduction too */
        auto reported = [&] {
            Failed failed = context.ill_formed(
                at, "ext:clang_type_traits", "incomplete type '{}' {}", t, use);
            context.note(c->where(), "forward declaration of '{}'",
                         Type::of_class(*c));
            return failed;
        };
        if (required)
            return reported();
        Diagnostics::Reported outside_immediate_context(context);
        return reported();
    };
    switch (trait) {
    case TypeTraitKind::IsBaseOf:
    case TypeTraitKind::IsPointerInterconvertibleBaseOf:
    case TypeTraitKind::IsVirtualBaseOf: {
        bool virtual_ = trait == TypeTraitKind::IsVirtualBaseOf;
        auto base = unqualified(types[0]).as_class();
        auto derived = unqualified(types[1]).as_class();
        if (!base || !derived || base->key() == ClassKey::Union ||
            derived->key() == ClassKey::Union)
            return false;
        if (!virtual_ && unqualified(types[0]) == unqualified(types[1]))
            return true;
        if (Checked made = complete(types[1]); !made)
            return made.failure();
        if (virtual_)
            return derived->virtual_base(*base).has_value();
        /* [basic.compound]/4: of a standard-layout class, any base
           subobject */
        return derived->derives_from(*base) &&
               (trait == TypeTraitKind::IsBaseOf ||
                derived->is_standard_layout());
    }
    case TypeTraitKind::ReferenceConstructsFromTemporary:
    case TypeTraitKind::ReferenceConvertsFromTemporary:
        return binds_temporary(
            at, types[0], types[1],
            trait == TypeTraitKind::ReferenceConstructsFromTemporary);
    case TypeTraitKind::LtSynthesizesFromSpaceship:
    case TypeTraitKind::LeSynthesizesFromSpaceship:
    case TypeTraitKind::GtSynthesizesFromSpaceship:
    case TypeTraitKind::GeSynthesizesFromSpaceship:
        return synthesizes_from_spaceship(at, trait, types[0], types[1]);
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
    /* ([impl.clang]: no object of an incomplete class is made, the result or
       a constructor's parameter) */
    if (converts) {
        if (types[1].as_class() && !types[1].is_complete())
            return false;
        for (Expression operand : expression->operands())
            if (operand.is_prvalue() && operand.type().as_class() &&
                !operand.type().is_complete())
                return false;
    }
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
    if (converts)
        object = types[1];
    object = object.element_type();
    auto c = object.as_class();
    if (!c)
        return true;
    Destruction ended = destruction(*c);
    if (!ended.accessible() || (trivially && c->has_nontrivial_destructor()))
        return false;
    if (!nothrow)
        return true;
    return nothrow_destructible(at, *c);
}

/* what the overloaded operator `op` makes of `first` and `second`, `first`
   when none takes them, asked as `unrelated` */
Analysed<Optional<Expression>>
ExpressionRules::unrelated_operator(Location at, PreprocessingOpOrPunc op,
                                    Expression first, Expression second)
{
    return unrelated(context, [&]() -> Analysed<Expression> {
        auto called = overloaded_operator(at, op, first, second);
        if (!called)
            return called.failure();
        return called->value_or(first);
    });
}

/* `e` or a part of it is a call of an operator<=> */
static bool calls_three_way(Expression e)
{
    if ((e.kind() == ExpressionKind::Call ||
         e.kind() == ExpressionKind::MemberCall) &&
        e.called().name() ==
            Name::operator_of(PreprocessingOpOrPunc::Spaceship))
        return true;
    bool found = false;
    for (Expression operand : e.operands())
        found = found || calls_three_way(operand);
    return found;
}

/* [ext:clang_type_traits] __builtin_lt_synthesizes_from_spaceship(T, U)
   (and le, gt, ge): whether declval<T>() < declval<U>() chooses a candidate
   rewritten from an operator<=> ([over.match.oper]/3.4, /8) */
Analysed<bool> ExpressionRules::synthesizes_from_spaceship(Location at,
                                                           TypeTraitKind trait,
                                                           Type left,
                                                           Type right)
{
    PreprocessingOpOrPunc op = PreprocessingOpOrPunc::Less;
    if (trait == TypeTraitKind::LeSynthesizesFromSpaceship)
        op = PreprocessingOpOrPunc::LessEqual;
    if (trait == TypeTraitKind::GtSynthesizesFromSpaceship)
        op = PreprocessingOpOrPunc::Greater;
    if (trait == TypeTraitKind::GeSynthesizesFromSpaceship)
        op = PreprocessingOpOrPunc::GreaterEqual;
    if (left.is_void() || right.is_void())
        return false;
    Expression first = declared_value(context, at, left);
    Expression second = declared_value(context, at, right);
    auto made = unrelated_operator(at, op, first, second);
    if (!made)
        return made.failure();
    return *made && calls_three_way(**made);
}

/* [impl.clang] HasNonDeletedDefaultedEqualityComparison: no union; a
   lambda without captures; the operator== that const C& == const C&
   selects is defaulted and takes C (by value only if C is trivially
   copyable); each base passes, and each member (array element) is no
   reference, an enumeration that is trivially equality comparable, or a
   class that passes */
Analysed<bool> ExpressionRules::equality_of_subobjects(Location at, Class c,
                                                       PassedClasses &passed)
{
    if (!passed.insert(c.index()))
        return true;
    if (Checked made = TemplateRules(context).complete(c); !made)
        return made.failure();
    if (c.key() == ClassKey::Union)
        return false;
    if (c.is_closure())
        return c.is_empty();
    Type object = context.qualified(Type::of_class(c), {.const_ = true});
    Type reference = context.reference_to(object, true);
    Expression first = declared_value(context, at, reference);
    Expression second = declared_value(context, at, reference);
    auto made = unrelated_operator(at, PreprocessingOpOrPunc::EqualEqual, first,
                                   second);
    if (!made)
        return made.failure();
    if (!*made)
        return false;
    Expression chosen = **made;
    while (chosen.kind() != ExpressionKind::Call &&
           chosen.kind() != ExpressionKind::MemberCall) {
        Optional<Expression> inner;
        for (Expression operand : chosen.operands())
            inner = operand;
        if (!inner)
            return false;
        chosen = *inner;
    }
    Function f = chosen.called();
    ParameterList parameters = f.parameters();
    if (!f.is_defaulted() || f.is_deleted() || parameters.empty())
        return false;
    Type last = (*parameters.begin()).type;
    for (Parameter parameter : parameters)
        last = parameter.type;
    bool by_value = !last.as_reference();
    last = last.without_reference();
    if (last.unqualified() != Type::of_class(c) ||
        (by_value && !SpecialMemberRules(context).is_trivially_copyable(c)))
        return false;
    OwnedArray<Type> subobjects;
    for (BaseClass base : c.bases())
        subobjects.append(Type::of_class(base.base));
    for (Declaration d : c.members())
        if (auto member = d.as_data_member())
            subobjects.append(member->type());
    for (Type type : subobjects) {
        type = type.element_type();
        type = type.unqualified();
        if (type.as_reference())
            return false;
        if (type.is_enumeration()) {
            auto enumeration = equality_comparable(at, type);
            if (!enumeration || !*enumeration)
                return enumeration;
        }
        auto inner = type.as_class();
        if (!inner)
            continue;
        /* (a captureless lambda's closure compares as nothing) */
        if (inner->is_closure() && !inner->closure()->has_lambda_capture())
            continue;
        auto passes = equality_of_subobjects(at, *inner, passed);
        if (!passes || !*passes)
            return passes;
    }
    return true;
}

/* __is_trivially_equality_comparable: equality is that of the object
   representations */
Analysed<bool> ExpressionRules::equality_comparable(Location at, Type type)
{
    if (auto c = type.as_class()) {
        PassedClasses passed;
        auto compares = equality_of_subobjects(at, *c, passed);
        if (!compares || !*compares)
            return compares;
        return unique_representation(at, type, false);
    }
    /* (an enumeration's is the built-in comparison, unless an operator==
       takes it) */
    if (type.is_enumeration()) {
        Type reference = context.reference_to(
            context.qualified(type, {.const_ = true}), true);
        Expression first = declared_value(context, at, reference);
        Expression second = declared_value(context, at, reference);
        auto made = unrelated_operator(at, PreprocessingOpOrPunc::EqualEqual,
                                       first, second);
        if (!made)
            return made.failure();
        return !*made || ((*made)->kind() != ExpressionKind::Call &&
                          (*made)->kind() != ExpressionKind::MemberCall);
    }
    if (type.as_function_type() || type.as_reference() || type.is_void())
        return false;
    return unique_representation(at, type, false);
}

} // namespace cplusplus::sema2
