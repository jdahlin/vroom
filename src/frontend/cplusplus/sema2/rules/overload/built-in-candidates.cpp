/*
 * built-in-candidates.cpp: [over.built] the built-in operators as
 * candidates, see built-in-candidates.h.  Ported from
 * sema/overload/builtin-candidates.cpp.
 *
 * The types come from the operands and from what a class operand's
 * conversion functions yield ([impl.clang] not from its conversion function
 * templates).  Of the candidates with a pair of promoted arithmetic types
 * (/12-/18), whose operands convert independently, only those with the type
 * each operand is promoted to are formed: every other one converts the
 * operand worse, where one conversion function makes it.
 */
module;

#include <initializer_list>
#include <array>
#include <stdint.h>

module cplusplus;

import :internal;
import :rules_overload;
import :rules_conversion;
import :rules_template;

extern "C++" {

namespace cplusplus::sema2
{

template <class List> static void add_once(List &types, Type t)
{
    for (Type have : types)
        if (have == t)
            return;
    types.append(t);
}

static bool is_equality(PreprocessingOpOrPunc op)
{
    return op == PreprocessingOpOrPunc::EqualEqual ||
           op == PreprocessingOpOrPunc::ExclamationEqual;
}

static bool is_ordering(PreprocessingOpOrPunc op)
{
    switch (op) {
    case PreprocessingOpOrPunc::Less:
    case PreprocessingOpOrPunc::Greater:
    case PreprocessingOpOrPunc::LessEqual:
    case PreprocessingOpOrPunc::GreaterEqual:
    case PreprocessingOpOrPunc::Spaceship:
        return true;
    default:
        return false;
    }
}

/* what a binary operator's candidates are formed by: the arithmetic
   operator a compound assignment applies */
struct Applied {
    PreprocessingOpOrPunc op = PreprocessingOpOrPunc::Plus;
    bool assigns = true;
};

static Applied applied_operator(PreprocessingOpOrPunc op)
{
    switch (op) {
    case PreprocessingOpOrPunc::Equal:
        return {.op = op};
    case PreprocessingOpOrPunc::PlusEqual:
        return {.op = PreprocessingOpOrPunc::Plus};
    case PreprocessingOpOrPunc::MinusEqual:
        return {.op = PreprocessingOpOrPunc::Minus};
    case PreprocessingOpOrPunc::StarEqual:
        return {.op = PreprocessingOpOrPunc::Star};
    case PreprocessingOpOrPunc::SlashEqual:
        return {.op = PreprocessingOpOrPunc::Slash};
    case PreprocessingOpOrPunc::PercentEqual:
        return {.op = PreprocessingOpOrPunc::Percent};
    case PreprocessingOpOrPunc::CaretEqual:
        return {.op = PreprocessingOpOrPunc::Caret};
    case PreprocessingOpOrPunc::AmpersandEqual:
        return {.op = PreprocessingOpOrPunc::Ampersand};
    case PreprocessingOpOrPunc::BarEqual:
        return {.op = PreprocessingOpOrPunc::Bar};
    case PreprocessingOpOrPunc::LessLessEqual:
        return {.op = PreprocessingOpOrPunc::LessLess};
    case PreprocessingOpOrPunc::GreaterGreaterEqual:
        return {.op = PreprocessingOpOrPunc::GreaterGreater};
    default:
        return {.op = op, .assigns = false};
    }
}

/* /17, /18, /22, /24: operators of integral operands alone */
static bool integral_only(PreprocessingOpOrPunc op)
{
    switch (op) {
    case PreprocessingOpOrPunc::Percent:
    case PreprocessingOpOrPunc::LessLess:
    case PreprocessingOpOrPunc::GreaterGreater:
    case PreprocessingOpOrPunc::Ampersand:
    case PreprocessingOpOrPunc::Caret:
    case PreprocessingOpOrPunc::Bar:
        return true;
    default:
        return false;
    }
}

static Type referred_type(Type type)
{
    if (auto reference = type.as_reference())
        return reference->referred();
    return type;
}

/* a pointer to an object type, of which arithmetic is */
static bool to_object(Type type)
{
    auto pointer = type.as_pointer();
    return pointer && !pointer->pointee().is_void() &&
           !pointer->pointee().as_function_type();
}

void BuiltInCandidates::add(Type first, Type second)
{
    candidates.append(Candidate{first, second});
}

/* the types of `value`, an operand or what a conversion function yields */
void BuiltInCandidates::add_types(Expression value, Operand &types)
{
    if (auto array = value.type().as_array()) {
        add_once(types.pointers, context.pointer_to(array->element()));
        return;
    }
    Type type = value.type().unqualified();
    bool object = type.is_arithmetic() || type.as_pointer() || type.as_vector();
    /* [ext:clang_atomic]: an atomic object is assigned to as it is, and is
       read as a value of its value type */
    if (auto atomic = type.as_atomic()) {
        if (value.is_lvalue())
            add_once(types.objects, context.reference_to(value.type(), true));
        type = atomic->value().unqualified();
        object = false;
        if (type.is_integral()) {
            add_once(types.arithmetic, type);
            return;
        }
    }
    if (type.as_vector())
        add_once(types.vectors, type);
    /* [impl.clang]: _Float16 and __bf16 are no candidate's types; an operand
       of one takes the promoted types */
    if (is_half_format(type.fundamental_type()))
        types.any_arithmetic = true;
    else if (type.is_floating_point())
        add_once(types.arithmetic, type);
    else if (auto enumeration = type.as_enumeration();
             enumeration && !enumeration->is_scoped())
        add_once(types.arithmetic,
                 Type::fundamental(enumeration->promotion_type()));
    else if (type.is_integral())
        add_once(types.arithmetic,
                 Type::fundamental(ConversionRules(context).promoted(value)));
    if (type.is_enumeration())
        add_once(types.enumerations, type);
    if (type.as_pointer())
        add_once(types.pointers, type);
    if (type.as_function_type())
        add_once(types.pointers, context.pointer_to(type));
    if (type.as_member_pointer())
        add_once(types.member_pointers, type);
    if (type == Type::fundamental(FundamentalType::StdNullptrT))
        types.null_pointer = true;
    if (object && value.is_lvalue())
        add_once(types.objects, context.reference_to(value.type(), true));
}

Checked BuiltInCandidates::types_of(Expression operand, Operand &types)
{
    auto c = operand.type().as_class();
    if (!c) {
        add_types(operand, types);
        return done;
    }
    if (Checked made = TemplateRules(context).complete(*c); !made)
        return made;
    UserConversionRules conversions(context, false);
    OwnedArray<Declaration> found;
    if (Checked known = conversions.visible(*c, found); !known)
        return known;
    uint32_t arithmetic = 0;
    for (Declaration d : found) {
        if (auto t = d.as_template()) {
            auto pattern = t->pattern();
            types.any_arithmetic = types.any_arithmetic ||
                                   (pattern && pattern->as_function() &&
                                    !pattern->as_function()->is_explicit());
            continue;
        }
        auto f = d.as_function();
        if (!f || f->is_explicit())
            continue;
        auto value = conversions.result(operand, *f);
        if (!value)
            return value.failure();
        UserConversionRules::Read read(context, *value);
        add_types(*value, types);
        if (value->type().is_arithmetic() || value->type().is_enumeration())
            arithmetic++;
    }
    types.any_arithmetic = types.any_arithmetic || arithmetic > 1;
    return done;
}

/* /12-/18's promoted arithmetic types ([ext:gnu_float128]'s __float128
   where the target has it) */
void BuiltInCandidates::add_promoted(Operand &types)
{
    if (!types.any_arithmetic)
        return;
    for (FundamentalType type :
         {FundamentalType::Int, FundamentalType::LongInt,
          FundamentalType::LongLongInt, FundamentalType::UnsignedInt,
          FundamentalType::UnsignedLongInt,
          FundamentalType::UnsignedLongLongInt, FundamentalType::Float,
          FundamentalType::Double, FundamentalType::LongDouble})
        add_once(types.arithmetic, Type::fundamental(type));
    if (context.has_float128())
        add_once(types.arithmetic,
                 Type::fundamental(FundamentalType::Float128));
}

/* /3-/10: the candidates of a prefix operator */
void BuiltInCandidates::unary(const Operand &operand)
{
    Type none = Type::fundamental(FundamentalType::Void);
    bool star = op == PreprocessingOpOrPunc::Star;
    bool tilde = op == PreprocessingOpOrPunc::Tilde;
    if (op == PreprocessingOpOrPunc::Exclamation)
        add(Type::fundamental(FundamentalType::Bool), none);
    if (op == PreprocessingOpOrPunc::PlusPlus ||
        op == PreprocessingOpOrPunc::MinusMinus)
        for (Type t : operand.objects)
            add(t, none);
    if (star || op == PreprocessingOpOrPunc::Plus)
        for (Type t : operand.pointers)
            if (!star || !t.as_pointer()->pointee().is_void())
                add(t, none);
    if (tilde || op == PreprocessingOpOrPunc::Plus ||
        op == PreprocessingOpOrPunc::Minus)
        for (Type t : operand.arithmetic)
            if (!tilde || !t.is_floating_point())
                add(t, none);
    /* ([impl.clang]: a vector type for each of these three) */
    if (tilde || op == PreprocessingOpOrPunc::Plus ||
        op == PreprocessingOpOrPunc::Minus)
        for (Type t : operand.vectors)
            add(t, none);
}

/* the operands' pointer types, each also with the more qualified pointees
   that the qualifiers in use allow: two pointers convert to the type that
   has the qualifiers of both */
void BuiltInCandidates::pointer_types(const Operand &l, const Operand &r,
                                      ScratchFrame<Type> &types)
{
    for (Type t : l.pointers)
        add_once(types, t);
    for (Type t : r.pointers)
        add_once(types, t);
    bool const_ = false;
    bool volatile_ = false;
    for (Type t : types) {
        CvQualifiers cv = t.as_pointer()->pointee().qualifiers();
        const_ = const_ || cv.const_;
        volatile_ = volatile_ || cv.volatile_;
    }
    uint32_t written = types.size();
    for (uint32_t i = 0; i < written; i++) {
        Type pointee = types[i].as_pointer()->pointee();
        if (pointee.as_function_type())
            continue;
        if (const_)
            add_once(types, context.pointer_to(context.qualified(
                                pointee, CvQualifiers{.const_ = true})));
        if (volatile_)
            add_once(types, context.pointer_to(context.qualified(
                                pointee, CvQualifiers{.volatile_ = true})));
        if (const_ && volatile_)
            add_once(types, context.pointer_to(context.qualified(
                                pointee, CvQualifiers{.const_ = true,
                                                      .volatile_ = true})));
    }
}

/* /15, /16: the candidates of a comparison with two parameters of one
   type */
void BuiltInCandidates::same_type(const Operand &l, const Operand &r)
{
    ScratchFrame<Type> types(context.scratch);
    pointer_types(l, r, types);
    if (is_equality(op)) {
        for (Type t : l.member_pointers)
            add_once(types, t);
        for (Type t : r.member_pointers)
            add_once(types, t);
        if (l.null_pointer || r.null_pointer)
            add_once(types, Type::fundamental(FundamentalType::StdNullptrT));
    }
    for (Type t : l.enumerations)
        add_once(types, t);
    for (Type t : r.enumerations)
        add_once(types, t);
    /* [impl.clang]: pointers to functions have no built-in <=> */
    bool three_way = op == PreprocessingOpOrPunc::Spaceship;
    for (Type t : types) {
        auto pointer = t.as_pointer();
        if (three_way && pointer && pointer->pointee().as_function_type())
            continue;
        add(t, t);
    }
}

/* /13, /19: a pointer to an object and an integer; /14: two pointers */
void BuiltInCandidates::pointer_arithmetic(const Operand &l, const Operand &r,
                                           bool assigns)
{
    Type difference = Type::fundamental(context.difference_type());
    bool minus = op == PreprocessingOpOrPunc::Minus;
    const OwnedArray<Type> *pointers = &l.pointers;
    if (assigns)
        pointers = &l.objects;
    for (Type p : *pointers)
        if (to_object(referred_type(p)))
            add(p, difference);
    if (!assigns && !minus)
        for (Type p : r.pointers)
            if (to_object(p))
                add(difference, p);
    if (!minus)
        return;
    ScratchFrame<Type> types(context.scratch);
    pointer_types(l, r, types);
    for (Type p : types)
        if (to_object(p))
            add(p, p);
}

/* /11: "For every quintuple (C1, C2, T, cv1, cv2), where C2 is a class type,
   C1 is the same type as C2 or is a derived class of C2" */
void BuiltInCandidates::member_access(const Operand &l, const Operand &r)
{
    for (Type p : l.pointers)
        for (Type member : r.member_pointers) {
            auto c = p.as_pointer()->pointee().as_class();
            auto of = member.as_member_pointer()->class_type().as_class();
            if (c && of && (*c == *of || c->find_base(*of).count == 1))
                add(p, member);
        }
}

/* /25: "For every pair of promoted arithmetic types L and R ... LR
   operator?:(bool, L, R)"; /26: "For every type T, where T is a pointer,
   pointer-to-member, or scoped enumeration type ... T operator?:(bool, T,
   T)" */
void BuiltInCandidates::conditional(const Operand &l, const Operand &r)
{
    for (Type first : l.arithmetic)
        for (Type second : r.arithmetic)
            add(first, second);
    /* ([impl.clang]: and every pair of vector types) */
    for (Type first : l.vectors)
        for (Type second : r.vectors)
            add(first, second);
    ScratchFrame<Type> types(context.scratch);
    pointer_types(l, r, types);
    for (const Operand *operand : {&l, &r}) {
        for (Type t : operand->member_pointers)
            add_once(types, t);
        for (Type t : operand->enumerations)
            if (t.is_scoped_enumeration())
                add_once(types, t);
    }
    for (Type t : types)
        add(t, t);
}

/* /11-/18, /18-/24: the candidates of a binary operator */
void BuiltInCandidates::binary(const Operand &l, const Operand &r)
{
    if (op == PreprocessingOpOrPunc::PlusPlus ||
        op == PreprocessingOpOrPunc::MinusMinus) {
        for (Type t : l.objects)
            add(t, Type::fundamental(FundamentalType::Int));
        return;
    }
    if (op == PreprocessingOpOrPunc::ArrowStar) {
        member_access(l, r);
        return;
    }
    Applied applied = applied_operator(op);
    if (applied.op == PreprocessingOpOrPunc::AmpersandAmpersand ||
        applied.op == PreprocessingOpOrPunc::BarBar) {
        Type boolean = Type::fundamental(FundamentalType::Bool);
        add(boolean, boolean);
        return;
    }
    if (op == PreprocessingOpOrPunc::Question) {
        conditional(l, r);
        return;
    }
    /* ([impl.clang]: for every pair of the operands' vector types, of an
       operator that floating-point operands have too) */
    bool subscript = applied.op == PreprocessingOpOrPunc::LeftBracket;
    bool integral = integral_only(applied.op);
    if (applied.op != PreprocessingOpOrPunc::Equal && !integral && !subscript &&
        applied.op != PreprocessingOpOrPunc::Spaceship)
        for (Type from : r.vectors) {
            if (!applied.assigns)
                for (Type to : l.vectors)
                    add(to, from);
            else
                for (Type to : l.objects)
                    if (referred_type(to).as_vector())
                        add(to, from);
        }
    /* the left parameter: a reference to an object it designates (/18-/22),
       or a type it converts to */
    const OwnedArray<Type> *assigned = &l.arithmetic;
    if (applied.assigns)
        assigned = &l.objects;
    if (!subscript)
        for (Type to : *assigned)
            for (Type from : r.arithmetic) {
                Type object = referred_type(to);
                if (!object.as_pointer() && !object.as_vector() &&
                    (!integral || (!object.is_floating_point() &&
                                   !from.is_floating_point())))
                    add(to, from);
            }
    /* /20: "For every pair (T, VQ), where T is any type ... T*VQ&
       operator=(T*VQ&, T*)" */
    if (applied.op == PreprocessingOpOrPunc::Equal)
        for (Type to : l.objects)
            if (referred_type(to).as_pointer())
                add(to, referred_type(to).unqualified());
    if (subscript || applied.op == PreprocessingOpOrPunc::Plus ||
        applied.op == PreprocessingOpOrPunc::Minus)
        pointer_arithmetic(l, r, applied.assigns);
    if (is_equality(op) || is_ordering(op))
        same_type(l, r);
}

/* [over.match.best]/2 of the candidates: no argument's conversion worse, one
   better */
struct BuiltInOrder {
    ConversionSequenceRules &ranking;
    uint32_t operands;
    /* a row of `operands` sequences a candidate */
    const OwnedArray<ConversionSequence> &sequences;

    bool candidate(uint32_t i) const
    {
        for (uint32_t k = 0; k < operands; k++)
            if (sequences[i * operands + k].form ==
                ConversionSequence::Form::Bad)
                return false;
        return true;
    }
    Analysed<bool> better(uint32_t a, uint32_t b)
    {
        bool some = false;
        for (uint32_t k = 0; k < operands; k++) {
            int order = ranking.compare(sequences[a * operands + k],
                                        sequences[b * operands + k]);
            if (order > 0)
                return false;
            some = some || order < 0;
        }
        return some;
    }
};

Analysed<BuiltInCandidates::Chosen> BuiltInCandidates::best()
{
    Type nothing = Type::fundamental(FundamentalType::Void);
    Operand l;
    Operand r;
    if (Checked known = types_of(left, l); !known)
        return known.failure();
    if (right)
        if (Checked known = types_of(*right, r); !known)
            return known.failure();
    if (!l.arithmetic.empty() || !r.arithmetic.empty() || l.any_arithmetic ||
        r.any_arithmetic) {
        add_promoted(l);
        add_promoted(r);
    }
    uint32_t operands = 1;
    if (right) {
        operands = 2;
        binary(l, r);
    } else {
        unary(l);
    }
    OwnedArray<ConversionSequence> sequences;
    for (Candidate candidate : candidates) {
        auto first = ranking.implicit(left, candidate[0]);
        if (!first)
            return first.failure();
        sequences.append(*first);
        if (!right)
            continue;
        auto second = ranking.implicit(*right, candidate[1]);
        if (!second)
            return second.failure();
        sequences.append(*second);
    }
    BuiltInOrder order{
        .ranking = ranking, .operands = operands, .sequences = sequences};
    auto choice = best_choice(order, candidates.size());
    if (!choice)
        return choice.failure();
    if (!choice->best)
        return Chosen{.types = {nothing, nothing}, .ambiguous = false};
    bool ambiguous = !choice->unique;
    for (uint32_t k = 0; k < operands; k++)
        ambiguous =
            ambiguous || sequences[*choice->best * operands + k].ambiguous;
    return Chosen{.types = candidates[*choice->best], .ambiguous = ambiguous};
}

Analysed<Expression> BuiltInCandidates::converted(const Chosen &chosen,
                                                  Expression operand,
                                                  bool first)
{
    if (!operand.type().as_class())
        return operand;
    Type to = chosen.types[1];
    if (first)
        to = chosen.types[0];
    auto sequence = ranking.implicit(operand, to);
    if (!sequence)
        return sequence.failure();
    return UserConversionRules(context, false)
        .converted(operand, *sequence->by);
}

} // namespace cplusplus::sema2

} // extern "C++"
