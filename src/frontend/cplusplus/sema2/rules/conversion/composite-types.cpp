/*
 * composite-types.cpp: [conv.qual] cv-combined types and [expr.type]/3 the
 * composite pointer type, see composite-types.h.
 */
#include "composite-types.h"
#include "standard-conversions.h"
#include "../overload/overloaded-address.h"
#include "../template/templates.h"

namespace cplusplus::sema2
{

/* (an array's cv-qualifiers are its elements',
   [basic.type.qualifier]/3) */
static bool same_bound_or_unknown(ArrayType a, ArrayType b)
{
    /* [ext:clang_vla]: run-time bounds are the same ones written once */
    if (a.is_variable() || b.is_variable())
        return a.is_variable() && b.is_variable() &&
               a.variable_bound() == b.variable_bound();
    if (a.has_dependent_bound() || b.has_dependent_bound())
        return false;
    return !a.has_bound() || !b.has_bound() || a.bound() == b.bound();
}

/* whether two similar types agree on which of their arrays have a bound */
bool same_bounds(Type a, Type b, bool dropped)
{
    while (true) {
        auto aa = a.as_array();
        auto ab = b.as_array();
        if (aa && ab) {
            if (aa->has_bound() != ab->has_bound() &&
                !(dropped && aa->has_bound()))
                return false;
            a = aa->element();
            b = ab->element();
        } else if (a.as_pointer() && b.as_pointer()) {
            a = a.as_pointer()->pointee();
            b = b.as_pointer()->pointee();
        } else if (a.as_member_pointer() && b.as_member_pointer()) {
            a = a.as_member_pointer()->member_type();
            b = b.as_member_pointer()->member_type();
        } else {
            return true;
        }
    }
}

bool similar_types(Type a, Type b)
{
    for (;;) {
        if (a == b)
            return true;
        auto aa = a.as_array();
        auto ab = b.as_array();
        if (aa || ab) {
            if (!aa || !ab || !same_bound_or_unknown(*aa, *ab))
                return false;
            a = aa->element();
            b = ab->element();
            continue;
        }
        if (a.unqualified() == b.unqualified())
            return true;
        auto pa = a.as_pointer();
        auto pb = b.as_pointer();
        auto ma = a.as_member_pointer();
        auto mb = b.as_member_pointer();
        if (pa && pb) {
            a = pa->pointee();
            b = pb->pointee();
        } else if (ma && mb && ma->class_type() == mb->class_type()) {
            a = ma->member_type();
            b = mb->member_type();
        } else {
            return false;
        }
    }
}

bool reference_compatible(Context &context, Type t1, Type t2)
{
    if (t1.as_function_type() && t2.as_function_type())
        return OverloadedAddress(context).compatible(t2, t1);
    /* (most bindings: one type but for its own cv-qualifiers, which no
       pointer type need be made to compare) */
    if (!t1.as_array() && !t2.as_array() &&
        t1.unqualified() == t2.unqualified()) {
        CvQualifiers cv1 = t1.qualifiers();
        CvQualifiers cv2 = t2.qualifiers();
        return (!cv2.const_ || cv1.const_) && (!cv2.volatile_ || cv1.volatile_);
    }
    if (!similar_types(t1, t2))
        return false;
    Optional<bool> converts = qualification_convertible(context.pointer_to(t2),
                                                        context.pointer_to(t1));
    return converts && *converts;
}

/* a level of two cv-decompositions combined, and whether it or a level
   below differs from either's, which makes the levels above const */
struct Combined {
    Type type;
    bool changed;
};

static Optional<Combined> combine(Context &context, Type a, Type b)
{
    auto aa = a.as_array();
    auto ab = b.as_array();
    if (aa || ab) {
        if (!aa || !ab)
            return none_value;
        if (a == b)
            return Combined{.type = a, .changed = false};
        if (!same_bound_or_unknown(*aa, *ab))
            return none_value;
        auto element = combine(context, aa->element(), ab->element());
        if (!element)
            return none_value;
        bool differ = aa->has_bound() != ab->has_bound();
        Optional<uint32_t> bound;
        if (aa->has_bound() && ab->has_bound())
            bound = aa->bound();
        Type of = element->type;
        /* [impl.clang] */
        if (differ)
            of = context.qualified(of, CvQualifiers{.const_ = true});
        return Combined{.type = context.array_of(of, bound),
                        .changed = differ || element->changed};
    }
    CvQualifiers x = a.qualifiers();
    CvQualifiers y = b.qualifiers();
    CvQualifiers cv{.const_ = x.const_ || y.const_,
                    .volatile_ = x.volatile_ || y.volatile_,
                    .restrict_ = x.restrict_ || y.restrict_,
                    .unaligned_ = x.unaligned_ || y.unaligned_};
    Type type = a.unqualified();
    bool below = false;
    auto pa = a.as_pointer();
    auto pb = b.as_pointer();
    auto ma = a.as_member_pointer();
    auto mb = b.as_member_pointer();
    if (pa && pb) {
        auto pointee = combine(context, pa->pointee(), pb->pointee());
        if (!pointee)
            return none_value;
        type = context.pointer_to(pointee->type);
        below = pointee->changed;
    } else if (ma && mb && ma->class_type() == mb->class_type()) {
        auto member = combine(context, ma->member_type(), mb->member_type());
        if (!member)
            return none_value;
        type = context.member_pointer_to(ma->class_type(), member->type);
        below = member->changed;
    } else if (!(a.unqualified() == b.unqualified())) {
        return none_value;
    }
    if (below)
        cv.const_ = true;
    return Combined{.type = context.qualified(type, cv),
                    .changed = below || !(cv == x) || !(cv == y)};
}

Optional<Type> cv_combined(Context &context, Type a, Type b)
{
    auto made = combine(context, a.unqualified(), b.unqualified());
    if (!made)
        return none_value;
    /* (a prvalue's own cv-qualifiers, level 0's, are not of the type) */
    return made->type.unqualified();
}

bool is_null_pointer_operand(Expression e)
{
    return e.type().unqualified() ==
               Type::fundamental(FundamentalType::StdNullptrT) ||
           (e.type().is_integral() && e.is_null_pointer_constant());
}

/* "pointer to noexcept function" and "pointer to function" of otherwise
   the same type: the latter */
static Optional<Type> throwing_of(Context &context, Type x, Type y)
{
    auto f = x.as_function_type();
    auto g = y.as_function_type();
    if (!f || !g)
        return none_value;
    if (f->is_noexcept() && context.pointer_to_throwing(*f).as_pointer() &&
        context.pointer_to_throwing(*f) == context.pointer_to(y))
        return y;
    if (g->is_noexcept() &&
        context.pointer_to_throwing(*g) == context.pointer_to(x))
        return x;
    return none_value;
}

/* the more derived of two reference-related classes, or the base
   ([dcl.init.ref]/4); none for unrelated ones */
struct Related {
    Type base, derived;
};

static Analysed<Optional<Related>> related_classes(Context &context, Type a,
                                                   Type b)
{
    Type x = a.unqualified();
    Type y = b.unqualified();
    if (x == y)
        return Optional<Related>(Related{.base = x, .derived = x});
    if (!x.as_class() || !y.as_class())
        return Optional<Related>();
    TemplateRules templates(context);
    for (Type completed : {x, y})
        if (Checked made = templates.complete(completed); !made)
            return made.failure();
    if (x.as_class()->derives_from(*y.as_class()))
        return Optional<Related>(Related{.base = y, .derived = x});
    if (y.as_class()->derives_from(*x.as_class()))
        return Optional<Related>(Related{.base = x, .derived = y});
    return Optional<Related>();
}

static Analysed<Optional<Type>> composite_of_pointers(Context &context, Type x,
                                                      Type y)
{
    Type a = x.as_pointer()->pointee();
    Type b = y.as_pointer()->pointee();
    CvQualifiers p = a.qualifiers();
    CvQualifiers q = b.qualifiers();
    CvQualifiers cv{.const_ = p.const_ || q.const_,
                    .volatile_ = p.volatile_ || q.volatile_,
                    .restrict_ = p.restrict_ || q.restrict_,
                    .unaligned_ = p.unaligned_ || q.unaligned_};
    /* "pointer to cv1 void" and a pointer to an object type or void */
    if ((a.is_void() && !b.as_function_type()) ||
        (b.is_void() && !a.as_function_type()))
        return Optional<Type>(context.pointer_to(
            context.qualified(Type::fundamental(FundamentalType::Void), cv)));
    if (auto throwing = throwing_of(context, a, b))
        return Optional<Type>(context.pointer_to(*throwing));
    if (a.as_class() && b.as_class()) {
        auto related = related_classes(context, a, b);
        if (!related)
            return related.failure();
        if (!*related)
            return Optional<Type>();
        return Optional<Type>(
            context.pointer_to(context.qualified((*related)->base, cv)));
    }
    return cv_combined(context, x, y);
}

static Analysed<Optional<Type>> composite_of_members(Context &context, Type x,
                                                     Type y)
{
    MemberPointerType a = *x.as_member_pointer();
    MemberPointerType b = *y.as_member_pointer();
    if (a.class_type() == b.class_type())
        if (auto combined = cv_combined(context, x, y))
            return combined;
    auto related = related_classes(context, a.class_type(), b.class_type());
    if (!related)
        return related.failure();
    if (!*related)
        return Optional<Type>();
    Type of = (*related)->derived;
    Type u = a.member_type();
    Type v = b.member_type();
    if (u.as_function_type() || v.as_function_type()) {
        if (u == v)
            return Optional<Type>(context.member_pointer_to(of, u));
        if (auto throwing = throwing_of(context, u, v))
            return Optional<Type>(context.member_pointer_to(of, *throwing));
        return Optional<Type>();
    }
    return Optional<Type>(cv_combined(context, context.member_pointer_to(of, u),
                                      context.member_pointer_to(of, v)));
}

Analysed<Optional<Type>> composite_pointer_type(Context &context, Expression a,
                                                Expression b)
{
    Type x = a.type().unqualified();
    Type y = b.type().unqualified();
    bool first = is_null_pointer_operand(a);
    bool second = is_null_pointer_operand(b);
    if (first && second)
        return Optional<Type>(Type::fundamental(FundamentalType::StdNullptrT));
    if (first &&
        (y.as_pointer() || y.as_member_pointer() || y.as_block_pointer()))
        return Optional<Type>(y);
    if (second &&
        (x.as_pointer() || x.as_member_pointer() || x.as_block_pointer()))
        return Optional<Type>(x);
    if (x.as_block_pointer() && x == y)
        return Optional<Type>(x);
    if (x.as_pointer() && y.as_pointer())
        return composite_of_pointers(context, x, y);
    if (x.as_member_pointer() && y.as_member_pointer())
        return composite_of_members(context, x, y);
    return Optional<Type>();
}

} // namespace cplusplus::sema2
