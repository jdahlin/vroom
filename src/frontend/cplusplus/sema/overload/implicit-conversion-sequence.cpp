/*
 * implicit-conversion-sequence.cpp: [over.best.ics] Implicit conversion
 * sequences, with [over.ics.scs] Standard conversion sequences, [over.ics.user]
 * User-defined conversion sequences and [over.ics.ref] Reference binding.
 *
 * [over.best.ics]/1: "An implicit conversion sequence is a sequence of
 * conversions used to convert an argument in a function call to the type of
 * the corresponding parameter of the function being called.  The sequence of
 * conversions is an implicit conversion as defined in [conv], which means it
 * is governed by the rules for initialization of an object or reference by a
 * single expression ([dcl.init], [dcl.init.ref])."  /3: "The implicit
 * conversion sequence is the one required to convert the argument expression
 * to the type of the parameter."  /9: "If no conversions are required to
 * match an argument to a parameter type, the implicit conversion sequence is
 * the standard conversion sequence consisting of the identity conversion".
 *
 * These only classify: the conversion of the chosen function's arguments is
 * initialize_with's, as for one candidate.  A conversion function makes
 * a sequence to a type that is no class (conversion-function.cpp); to a class
 * or a reference to one it is not analysed (form::unknown), nor is a
 * class analysis did not follow.
 */
#include <array>
#include "../../cplusplus-internal.h"
#include "frontend/cplusplus/sema.h"
#include "frontend/cplusplus/sema/class.h"
#include "frontend/cplusplus/sema/enum.h"

namespace cplusplus
{

namespace
{

using Sequence = SemanticAnalysis::ConversionSequence;

Sequence of_form(Sequence::Form kind)
{
    Sequence s;
    s.kind = kind;
    return s;
}

bool arithmetic_type(FundamentalType t)
{
    /* [ext:gnu_float128] arithmetic as the others are: a Conversion to or
       from every floating type but x87's long double, which clang refuses
       (binary128_conversion) */
    return fundamental_type_is_integral(t) || fundamental_type_is_floating(t) ||
           t == FundamentalType::Float128;
}

} // namespace

/*
 * [over.ics.scs]/1: "Table 17 summarizes the conversions defined in [conv]
 * and partitions them into four disjoint categories: Lvalue Transformation,
 * Qualification Adjustment, Promotion, and Conversion."  /3: "Each
 * conversion in Table 17 also has an associated rank (Exact Match,
 * Promotion, or Conversion). ... If that sequence contains a Conversion, the
 * sequence has Conversion rank; otherwise, if it contains a Promotion, the
 * sequence has Promotion rank; otherwise, the sequence has Exact Match
 * rank."
 *
 * The argument a, of a type that is no class, converted to to, which is
 * neither a class nor a reference.
 */
SemanticAnalysis::ConversionSequence
SemanticAnalysis::standard_conversion_sequence(const ExpressionMeaning &a,
                                               QualifiedType to)
{
    Sequence s = of_form(Sequence::Form::Standard);
    to = QualifiedType::make(to.unqualified(), cv_none);
    s.target = to;
    /* the Lvalue Transformations ([conv.array], [conv.func]); [conv.lval]
       drops the cv-qualifiers of a non-class type */
    QualifiedType from = QualifiedType::make(a.type.unqualified(), cv_none);
    const struct Type source = type_table[from.unqualified()];
    if (source.kind == Type::Kind::Array)
        from =
            QualifiedType::make(type_table.pointer_to(source.operand), cv_none);
    else if (source.kind == Type::Kind::Function)
        from = QualifiedType::make(type_table.pointer_to(a.type), cv_none);
    const struct Type f = type_table[from.unqualified()];
    const struct Type t = type_table[to.unqualified()];
    if (f.kind == Type::Kind::None || t.kind == Type::Kind::None)
        return of_form(Sequence::Form::Unknown);
    if (from.unqualified() == to.unqualified())
        return s;
    s.identity = false;
    s.rank = 2;
    /* [ext:clang_ext_vector_type] there is no conversion between two
       different extended vector types */
    if (f.kind == Type::Kind::ExtVector && t.kind == Type::Kind::ExtVector &&
        (f.bound != t.bound ||
         f.operand.unqualified() != t.operand.unqualified()))
        return of_form(Sequence::Form::Bad);
    /* [ext:gnu_vector_size] [impl.clang] -cc1's lax vector conversions
       (-flax-vector-conversions=all): two vectors of one size convert, a
       Conversion; an exact match stays better (x86's __m128, __m128d,
       __m128i overloads) */
    /* (the same elements and size in two vector types, one spelled with
       an attribute such as aligned: clang's is the same type, an exact
       match) */
    if (f.kind == Type::Kind::Vector && t.kind == Type::Kind::Vector &&
        f.operand.unqualified() == t.operand.unqualified()) {
        /* (another size: __m128 to __m256, no conversion; the elements'
           count, not the bytes, which a vector rounds up to a power of two) */
        if (f.bound != t.bound)
            return of_form(Sequence::Form::Bad);
        s.rank = 0;
        return s;
    }
    /* (and between an extended vector and a GNU vector: of the same
       element type and count a compatible conversion; clang's
       IsVectorConversion) */
    if (is_vector_kind(f.kind) && is_vector_kind(t.kind)) {
        if (fundamental_of(f.operand) == FundamentalType::Bool ||
            fundamental_of(t.operand) == FundamentalType::Bool)
            return of_form(Sequence::Form::Unknown);
        if (f.kind != t.kind &&
            f.operand.unqualified() == t.operand.unqualified() &&
            f.bound == t.bound) {
            s.vector = Sequence::VectorConversion::Compatible;
            return s;
        }
        if (size_of_type(from) != size_of_type(to))
            return of_form(Sequence::Form::Bad);
        s.vector = Sequence::VectorConversion::Lax;
        return s;
    }
    /* [ext:gnu_complex] [impl.clang] a complex value converts implicitly
       to no real type in C++; float's to double's is a promotion */
    if (f.kind == Type::Kind::Complex) {
        if (t.kind == Type::Kind::Complex) {
            if (fundamental_of(f.operand) == FundamentalType::Float &&
                fundamental_of(t.operand) == FundamentalType::Double)
                s.rank = 1;
            return s;
        }
        if (fundamental_of(to) != FundamentalType::Bool &&
            t.kind != Type::Kind::ClassType)
            return of_form(Sequence::Form::Bad);
    }
    FundamentalType ff = fundamental_of(from), tf = fundamental_of(to);
    /* [ext:gnu_complex] [impl.clang] a real arithmetic value converts
       implicitly to a complex type, ranked worse than every other Conversion
       (clang's ICR_Complex_Real_Conversion, ICK_Complex_Real:
       libstdc++'s complex<double>(_Complex double) beside complex(double,
       double) from a double, the exact match, which wins) */
    if (t.kind == Type::Kind::Complex && f.kind != Type::Kind::Complex &&
        arithmetic_type(ff) && ff != FundamentalType::Bool) {
        s.rank = 3;
        return s;
    }
    /* [ext:clang_ext_vector_type] an arithmetic scalar in every lane
       (vector_initialization; bool is not analysed): as clang ranks it,
       worse than every standard conversion to a scalar */
    if (t.kind == Type::Kind::ExtVector && arithmetic_type(ff) &&
        ff != FundamentalType::Bool) {
        s.rank = 3;
        return s;
    }
    /* [ext:clang_bit_int] a _BitInt neither promotes nor is promoted to:
       to or from another arithmetic type is a Conversion */
    if ((f.kind == Type::Kind::BitInt &&
         (t.kind == Type::Kind::BitInt || arithmetic_type(tf))) ||
        (t.kind == Type::Kind::BitInt && arithmetic_type(ff)))
        return s;
    if (f.kind == Type::Kind::Enumeration) {
        /* [conv.prom]/4: "A prvalue of an unscoped enumeration type whose
           underlying type is not fixed can be converted to a prvalue of the
           first of the following types that can represent all the values of
           the enumeration ... A prvalue of an unscoped enumeration type
           whose underlying type is fixed can be converted to a prvalue of
           its underlying type.  Moreover, if integral promotion can be
           applied to its underlying type, a prvalue of an unscoped
           enumeration type whose underlying type is fixed can also be
           converted to a prvalue of the promoted underlying type."
           [conv.integral]/1, [conv.fpint]/2, [conv.bool]: the rest are
           Conversions; a scoped enumeration converts implicitly to nothing
           ([dcl.enum]/10) */
        const EnumProperties &e = as_enumeration(f.entity)->properties();
        if (!e.complete())
            return of_form(Sequence::Form::Unknown);
        if (e.kind == EnumKind::Scoped || !arithmetic_type(tf))
            return of_form(Sequence::Form::Bad);
        if (e.fixed_underlying && tf == e.underlying) {
            s.rank = 1;
            s.to_underlying = true;
        } else if (tf == e.promoted) {
            s.rank = 1;
        }
        return s;
    }
    /* no standard conversion makes an enumeration */
    if (t.kind == Type::Kind::Enumeration)
        return of_form(Sequence::Form::Bad);
    if (arithmetic_type(ff) && arithmetic_type(tf)) {
        /* (x87's long double and __float128 hold none of the other's
           values: clang has no conversion between them) */
        if ((ff == FundamentalType::Float128 &&
             tf == FundamentalType::LongDouble) ||
            (ff == FundamentalType::LongDouble &&
             tf == FundamentalType::Float128))
            return of_form(Sequence::Form::Bad);
        /* [conv.prom]: the integral promotions; [conv.fpprom]/1: "A prvalue
           of type float can be converted to a prvalue of type double."
           Every other arithmetic conversion is a Conversion
           ([conv.integral], [conv.double], [conv.fpint], [conv.bool]) */
        if (fundamental_type_is_integral(ff) && integral_promotion(a) == tf)
            s.rank = 1;
        if (ff == FundamentalType::Float && tf == FundamentalType::Double)
            s.rank = 1;
        return s;
    }
    if (tf == FundamentalType::Bool) {
        /* [conv.bool]/1: "A prvalue of arithmetic, unscoped enumeration,
           pointer, or pointer-to-member type can be converted to a prvalue
           of type bool."  std::nullptr_t converts to bool only in a
           direct-initialization ([dcl.init]/17.8), and a parameter is
           copy-initialized */
        if (f.kind == Type::Kind::Pointer ||
            f.kind == Type::Kind::PointerToMember) {
            s.pointer_to_bool = true;
            return s;
        }
        return of_form(Sequence::Form::Bad);
    }
    /* C++03's null pointer constant ([diff.cpp03.expr]): an integral
       constant expression of value zero, a literal or not (false too) */
    bool cxx03 =
        !tokens.files.behavior.has(LanguageFeature::ListInitialization);
    bool prvalue = a.category == ValueCategory::Prvalue;
    bool null_pointer_constant =
        a.zero_literal || ff == FundamentalType::StdNullptrT ||
        (cxx03 && fundamental_type_is_integral(ff) && prvalue &&
         a.evaluation == Constness::Constant && a.value == 0);
    /* one whose value the analysis does not know yet: a prvalue's, or
       what reading a glvalue gives (a glvalue's evaluation is its
       address), which is a constant expression only for a const,
       non-volatile object ([expr.const]/2 in C++03: "const variables ...
       of integral or enumeration types initialized with constant
       expressions") */
    bool maybe_null = fundamental_type_is_integral(ff) && cxx03;
    if (prvalue)
        maybe_null = maybe_null && a.evaluation == Constness::Unknown;
    else
        maybe_null = maybe_null && a.type.cv() == cv_const &&
                     a.evaluation != Constness::NotConstant;
    if (tf == FundamentalType::StdNullptrT) {
        /* [conv.ptr]/1: "A null pointer constant of integral type can be
           converted to a prvalue of type std::nullptr_t." */
        if (null_pointer_constant)
            return s;
        if (maybe_null)
            return of_form(Sequence::Form::Unknown);
        return of_form(Sequence::Form::Bad);
    }
    if (t.kind == Type::Kind::PointerToMember) {
        /* [conv.mem]/1: "A null pointer constant ([conv.ptr]) can be
           converted to a pointer-to-member type"; /2, a pointer to member
           of a base, below */
        if (null_pointer_constant)
            return s;
        if (f.kind != Type::Kind::PointerToMember) {
            if (maybe_null || f.kind == Type::Kind::ClassType)
                return of_form(Sequence::Form::Unknown);
            return of_form(Sequence::Form::Bad);
        }
        /* [conv.qual]/3: Qualification Adjustment, of Exact Match rank */
        if (qualification_convertible(from, to)) {
            s.rank = 0;
            return s;
        }
        if (member_function_pointer_convertible(from, to)) {
            s.rank = 0;
            s.identity = false;
            return s;
        }
        if (f.operand.unqualified() != t.operand.unqualified())
            return of_form(Sequence::Form::Bad);
        /* [conv.mem]/2: "A prvalue of type "pointer to member of B of type
           cv T", where B is a class type, can be converted to a prvalue of
           type "pointer to member of D of type cv T", where D is a complete
           class derived from B"; ill-formed for an inaccessible, ambiguous
           or virtual base (not claimed: unknown).  LLVM's LVElement maps
           &LVElement::getIsDiscarded, a member of its base LVObject */
        if (f.operand.cv() == t.operand.cv() && f.entity && t.entity &&
            f.entity != t.entity &&
            entity_table[f.entity].kind == Entity::Kind::ClassType &&
            entity_table[t.entity].kind == Entity::Kind::ClassType) {
            require_complete(declared_or_none(t.entity));
            bool ambiguous = false;
            if (!entity_table[t.entity].details().size)
                return of_form(Sequence::Form::Unknown);
            if (!base_step(class_or_none(to), class_of(from), ambiguous))
                return of_form(Sequence::Form::Bad);
            OwnedArray<sema::Field> steps;
            if (ambiguous ||
                !nonvirtual_path(class_of(to), class_of(from), steps))
                return of_form(Sequence::Form::Unknown);
            /* [over.ics.rank]/4.4.3 and /4.4.6 order these as /4.4.4
               and /4.4.5 order D* to B*: the derived class first */
            s.base_from = class_of(t.entity);
            s.base_to = class_of(f.entity);
            return s;
        }
        return of_form(Sequence::Form::Unknown);
    }
    if (t.kind != Type::Kind::Pointer) {
        if (t.kind == Type::Kind::Fundamental &&
            f.kind != Type::Kind::ClassType)
            return of_form(Sequence::Form::Bad);
        /* [ext:gnu_vector_size] no pointer converts to a vector, and no
           scalar to a GNU vector (it splats as an operand only) */
        if (is_vector_kind(t.kind) && (f.kind == Type::Kind::Pointer ||
                                       f.kind == Type::Kind::PointerToMember))
            return of_form(Sequence::Form::Bad);
        if (t.kind == Type::Kind::Vector && arithmetic_type(ff))
            return of_form(Sequence::Form::Bad);
        return of_form(Sequence::Form::Unknown);
    }
    /* [conv.ptr]/1: "A null pointer constant can be converted to a pointer
       type; the result is the null pointer value of that type" */
    if (null_pointer_constant)
        return s;
    if (f.kind != Type::Kind::Pointer) {
        if (maybe_null)
            return of_form(Sequence::Form::Unknown);
        /* ([conv.mem]: a pointer to member converts to no pointer, nor
           does a vector) */
        if (f.kind == Type::Kind::Fundamental ||
            f.kind == Type::Kind::PointerToMember || is_vector_kind(f.kind))
            return of_form(Sequence::Form::Bad);
        return of_form(Sequence::Form::Unknown);
    }
    /* [conv.qual]/3: a qualification conversion: Qualification Adjustment,
       of Exact Match rank */
    if (qualification_convertible(from, to)) {
        s.rank = 0;
        return s;
    }
    /* [conv.fctptr]: a function pointer conversion, of Exact Match rank
       ([over.ics.scs] Table 19) */
    if (function_pointer_convertible(from, to)) {
        s.rank = 0;
        s.identity = false;
        return s;
    }
    QualifiedType pointee = f.operand, target_pointee = t.operand;
    const struct Type fp = type_table[pointee.unqualified()];
    const struct Type tp = type_table[target_pointee.unqualified()];
    /* The supported function pointer conversion was handled above.
       [conv.fctptr]/1 has no conversion in the reverse direction. */
    if (fp.kind == Type::Kind::Function && tp.kind == Type::Kind::Function)
        return of_form(Sequence::Form::Bad);
    /* ([ext:microsoft_unaligned] __unaligned may be dropped) */
    const Qualifiers pointee_cv = qualifiers_through_arrays(pointee);
    bool cv_kept = !pointee_cv.without(target_pointee.cv() | cv_unaligned);
    /* [conv.ptr]/2: "A prvalue of type "pointer to cv T", where T is an
       object type, can be converted to a prvalue of type "pointer to cv
       void"" (then a qualification conversion) */
    if (tp.kind == Type::Kind::Fundamental &&
        tp.fundamental == FundamentalType::Void && is_object_pointer(from)) {
        if (!cv_kept)
            return of_form(Sequence::Form::Bad);
        s.to_void_pointer = true;
        s.qualification_after =
            static_cast<bool>(target_pointee.cv().without(pointee_cv));
        if (fp.kind == Type::Kind::ClassType)
            s.base_from = class_of(fp.entity);
        return s;
    }
    /* [conv.ptr]/3: "A prvalue of type "pointer to cv D", where D is a
       complete class type, can be converted to a prvalue of type "pointer
       to cv B", where B is a base class of D." */
    if (fp.kind == Type::Kind::ClassType && tp.kind == Type::Kind::ClassType) {
        if (entity_table[fp.entity].kind != Entity::Kind::ClassType ||
            entity_table[tp.entity].kind != Entity::Kind::ClassType)
            return of_form(Sequence::Form::Unknown);
        bool ambiguous = false;
        require_complete(declared_or_none(fp.entity));
        if (!entity_table[fp.entity].details().size || !cv_kept ||
            !base_step(class_or_none(pointee), class_of(target_pointee),
                       ambiguous))
            return of_form(Sequence::Form::Bad);
        s.ambiguous_base = ambiguous;
        s.base_from = class_of(fp.entity);
        s.base_to = class_of(tp.entity);
        return s;
    }
    /* [diff.lex]/3: a string literal to char*, wchar_t* and so on (the
       target's pointee the element type, not const): C++03's deprecated
       conversion, clang's extension since C++11 (-Wwritable-strings).
       [impl.clang] since C++11 a function that needs it is worse than any
       viable function that does not (even one called through an ellipsis
       or by a user-defined conversion), whatever the other arguments
       (better in overload-resolution.cpp); it is of Conversion rank
       between functions that all need it.  C++03 ranks it Exact Match,
       worse than a sequence without it (CWG 83, overload-resolution.cpp).
       The conversion itself
       is standard_conversion's (standard-conversions.cpp). */
    if (a.string_literal &&
        pointee.unqualified() == target_pointee.unqualified() &&
        !target_pointee.cv()) {
        /* C++03 4.2/2 ([diff.lex]/3): an array-to-pointer conversion, Exact
           Match ([over.ics.scs]/3) */
        if (!tokens.files.behavior.has(LanguageFeature::ListInitialization))
            s.rank = 0;
        s.string_literal_to_char_pointer = true;
        return s;
    }
    /* [conv.ptr]: an object pointer and a function pointer have no standard
       conversion between them (both function pointers were handled above) */
    if (fp.kind == Type::Kind::None || tp.kind == Type::Kind::None)
        return of_form(Sequence::Form::Unknown);
    return of_form(Sequence::Form::Bad);
}

/*
 * [over.best.ics]/6: "When the parameter has a class type and the argument
 * expression has the same type, the implicit conversion sequence is an
 * identity conversion.  When the parameter has a class type and the
 * argument expression has a derived class type, the implicit conversion
 * sequence is a derived-to-base conversion from the derived class to the
 * base class. ... A derived-to-base conversion has Conversion rank".
 * Otherwise [over.ics.user]/1: "A user-defined conversion sequence consists
 * of an initial standard conversion sequence followed by a user-defined
 * conversion ([class.conv]) followed by a second standard conversion
 * sequence.  If the user-defined conversion is specified by a constructor
 * ([class.conv.ctor]), the initial standard conversion sequence converts
 * the source type to the type of the first parameter of that constructor."
 * The constructors are those of [over.match.copy]/1.1, "the converting
 * constructors of T"; [over.best.ics]/4: in that overload resolution, of
 * a constructor's first parameter, "user-defined conversion sequences are
 * not considered".  [over.best.ics]/10: "If several different sequences of
 * conversions exist that each convert the argument to the parameter type,
 * the implicit conversion sequence associated with the parameter is
 * defined to be the unique conversion sequence designated the ambiguous
 * conversion sequence."
 */
/* whether the class has a conversion function that is no explicit one
   (or conversion functions this does not follow): one a copy-initialization
   may use ([class.conv.fct]/2) */
bool SemanticAnalysis::has_implicit_conversion_functions(sema::Class c) const
{
    if (entity_table[c].kind != Entity::Kind::ClassType ||
        base_has_conversion_functions(c))
        return true;
    for (sema::Declared f : overloads_of(own_conversion_functions(c)))
        if (!entity_table[f].conversion_function || !entity_table[f].explicit_)
            return true;
    return false;
}

/* the specializations of class to's converting constructor templates for the
   argument a.  The candidates of one operator ask the same of the same
   classes: that there is none is remembered for an argument of a complete
   class or one that is no constant, whose type and category are all that
   deduction sees, until a declaration may change it */
AnalysisResult SemanticAnalysis::converting_specializations(
    const ExpressionMeaning &a, sema::Class to,
    OwnedArray<OverloadCandidate> &specializations)
{
    const struct Type &from = type_table[a.type.unqualified()];
    const bool remembers = ((from.kind == Type::Kind::ClassType &&
                             entity_table[from.entity].details().size) ||
                            (from.kind == Type::Kind::Fundamental &&
                             a.evaluation == Constness::NotConstant)) &&
                           to.byte_size();
    const RefusedConversion asked = {.to = to,
                                     .from = a.type,
                                     .category = a.category,
                                     .horizon = lookup_horizon};
    if (refused_conversions_at != entity_table.visible_changes) {
        refused_conversions.clear();
        refused_conversions_at = entity_table.visible_changes;
    }
    bool refused = false;
    for (const RefusedConversion &one : refused_conversions)
        refused |= one == asked;
    if (remembers && refused)
        return AnalysisResult::WellFormed;
    const size_t before = specializations.size();
    VTRY(r, constructor_template_candidates(SyntaxRef(), to, {&a, 1}, true,
                                            specializations));
    /* (deducing may have completed a class) */
    if (remembers && specializations.size() == before &&
        refused_conversions_at == entity_table.visible_changes)
        refused_conversions.append(asked);
    return AnalysisResult::WellFormed;
}

SemanticAnalysis::ConversionSequence
SemanticAnalysis::class_sequence(const ExpressionMeaning &a, QualifiedType to,
                                 bool user_defined)
{
    const Optional<sema::Class> c1_class = as_class(to);
    if (!c1_class)
        return of_form(Sequence::Form::Unknown);
    const sema::Class c1 = c1_class.value();
    const struct Type y = type_table[a.type.unqualified()];
    if (y.kind == Type::Kind::ClassType) {
        const Optional<sema::Class> c2_class = as_class(a.type);
        if (!c2_class)
            return of_form(Sequence::Form::Unknown);
        const sema::Class c2 = c2_class.value();
        Sequence s = of_form(Sequence::Form::Standard);
        s.target = QualifiedType::make(to.unqualified(), cv_none);
        if (c1 == c2)
            return s;
        bool ambiguous = false;
        require_complete(c2);
        if (c2.complete() && base_step(c2, c1, ambiguous)) {
            /* /6: the sequence all the same; ill-formed once selected */
            s.ambiguous_base = ambiguous;
            s.identity = false;
            s.rank = 2;
            s.base_from = c2;
            s.base_to = c1;
            return s;
        }
    } else if (y.kind == Type::Kind::None) {
        return of_form(Sequence::Form::Unknown);
    }
    if (!user_defined)
        return of_form(Sequence::Form::Bad);
    return user_defined_conversion(a, to, false);
}

/*
 * [over.ics.ref]/1: "When a parameter of reference type binds directly
 * ([dcl.init.ref]) to an argument expression, the implicit conversion
 * sequence is the identity conversion, unless the argument expression has
 * a type that is a derived class of the parameter type, in which case the
 * implicit conversion sequence is a derived-to-base Conversion".  /2: "When
 * a parameter of reference type is not bound directly to an argument
 * expression, the conversion sequence is the one required to convert the
 * argument expression to the referenced type according to
 * [over.best.ics]."  /3: "Except for an implicit object parameter ... a
 * standard conversion sequence cannot be formed if it requires binding an
 * lvalue reference other than a reference to a non-volatile const type to
 * an rvalue or binding an rvalue reference to an lvalue other than a
 * function lvalue."  The cases are [dcl.init.ref]/5's, as reference_binding
 * has them.
 */
SemanticAnalysis::ConversionSequence
SemanticAnalysis::reference_sequence(const ExpressionMeaning &a,
                                     QualifiedType reference, bool user_defined)
{
    const struct Type r = type_table[reference.unqualified()];
    bool rvalue_reference = r.kind == Type::Kind::RvalueReference;
    QualifiedType t1 = r.operand, t2 = a.type;
    const struct Type x = type_table[t1.unqualified()];
    const struct Type y = type_table[t2.unqualified()];
    bool lvalue = a.category == ValueCategory::Lvalue;
    /* a const lvalue reference or an rvalue reference: one that binds to
       an rvalue (or a temporary) */
    Qualifiers referred_cv = qualifiers_of(t1);
    bool binds_rvalues = rvalue_reference || (referred_cv.has(cv_const) &&
                                              !referred_cv.has(cv_volatile));
    if (a.bit_field_width && lvalue && !binds_rvalues)
        /* [dcl.init.ref]/5: a non-const lvalue reference "shall not be bound
           to a bit-field" (not analysed); a const one is bound to a
           temporary, which [over.ics.ref]/2 ranks as the conversion to the
           referenced type, the same as below */
        return of_form(Sequence::Form::Unknown);
    Sequence s;
    if (x.kind == Type::Kind::ClassType || y.kind == Type::Kind::ClassType) {
        if ((x.kind == Type::Kind::ClassType && x.entity &&
             entity_table[x.entity].kind != Entity::Kind::ClassType) ||
            (y.kind == Type::Kind::ClassType && y.entity &&
             entity_table[y.entity].kind != Entity::Kind::ClassType) ||
            x.kind == Type::Kind::None || y.kind == Type::Kind::None)
            return of_form(Sequence::Form::Unknown);
        Optional<sema::Class> c1;
        Optional<sema::Class> c2;
        if (x.kind == Type::Kind::ClassType)
            c1 = class_or_none(x.entity);
        if (y.kind == Type::Kind::ClassType)
            c2 = class_or_none(y.entity);
        bool ambiguous = false;
        /* a base needs the complete derived class; the same class is
           reference-related to itself as it is ([dcl.init.ref]/5.1: a
           direct binding, no constructor: libc++'s concepts name
           pair<const string, J>& while J is being defined) */
        if (c1 != c2 && c2)
            require_complete(c2.value());
        bool related = c1 && c2 &&
                       (c1 == c2 || entity_table[c2.value()].details().size) &&
                       reference_related(t1, t2, ambiguous);
        if (related) {
            /* [dcl.init.ref]/5.1 and /5.3: bound directly when
               reference-compatible; /5.4.4: "cv1 shall be the same
               cv-qualification as, or greater cv-qualification than, cv2;
               and if the reference is an rvalue reference, the initializer
               expression shall not be an lvalue" ([ext:microsoft_unaligned]
               [impl.clang] whatever __unaligned) */
            if (t2.cv().without(t1.cv() | cv_unaligned))
                return of_form(Sequence::Form::Bad);
            if ((!lvalue && !binds_rvalues) || (rvalue_reference && lvalue))
                return of_form(Sequence::Form::Bad);
            s = of_form(Sequence::Form::Standard);
            if (c1 != c2) {
                s.ambiguous_base = ambiguous;
                s.identity = false;
                s.rank = 2;
                s.base_from = c2.value();
                s.base_to = c1.value();
            }
        } else {
            /* /5.1.2, /5.3.2, /5.4.1: only a user-defined conversion binds */
            if (!user_defined)
                return of_form(Sequence::Form::Bad);
            return user_defined_conversion(a, reference, false);
        }
    } else {
        if (x.kind == Type::Kind::None || y.kind == Type::Kind::None)
            return of_form(Sequence::Form::Unknown);
        bool compatible = reference_compatible(t1, t2);
        bool ambiguous = false;
        bool related = reference_related(t1, t2, ambiguous);
        bool function_lvalue = y.kind == Type::Kind::Function && lvalue;
        if (compatible && ((!rvalue_reference && lvalue) ||
                           (binds_rvalues && (!lvalue || function_lvalue)))) {
            /* /5.1, /5.3: bound directly */
            s = of_form(Sequence::Form::Standard);
            s.function_lvalue = function_lvalue;
        } else {
            if (!binds_rvalues || x.kind == Type::Kind::Function)
                return of_form(Sequence::Form::Bad);
            if (related &&
                (t2.cv().without(t1.cv()) || (rvalue_reference && lvalue)))
                return of_form(Sequence::Form::Bad);
            /* [conv]: no standard conversion makes an array of anything
               but an array (const char (&)[N] from an unsigned long: V8's
               TraceRingBuffer overload in heap.cc) */
            /* (nor does one from an array of another type: [dcl.init.general]
               copy-initializes no array from an array; llvm's
               ArrayRef<uint16_t[3]>(const T &) from uint16_t[2][3]) */
            if (x.kind == Type::Kind::Array && y.kind != Type::Kind::None)
                return of_form(Sequence::Form::Bad);
            /* /5.4.2: "the initializer expression is implicitly converted
               to a prvalue of type "cv1 T1".  The temporary materialization
               conversion is applied and the reference is bound to the
               result." */
            s = standard_conversion_sequence(a, t1);
            if (s.kind != Sequence::Form::Standard)
                return s;
            lvalue = false;
        }
    }
    s.reference = true;
    s.rvalue_reference = rvalue_reference;
    s.binds_rvalue = !lvalue;
    s.target = t1;
    return s;
}

SemanticAnalysis::ConversionSequence
SemanticAnalysis::implicit_conversion_sequence(const ExpressionMeaning &a,
                                               QualifiedType parameter,
                                               bool user_defined)
{
    /* [temp.inst]/2: the constructors and conversion functions a
       conversion uses: a specialization named only is defined here */
    const struct Type p = type_table[parameter.unqualified()];
    /* ([dcl.init.ref]/5.1: a reference bound to the same class needs no
       complete class, reference_sequence) */
    bool direct = false;
    if (p.kind == Type::Kind::LvalueReference ||
        p.kind == Type::Kind::RvalueReference) {
        const struct Type &r =
            type_table[referenced_type(parameter).unqualified()];
        const struct Type &y =
            type_table[referenced_type(a.type).unqualified()];
        direct = r.kind == Type::Kind::ClassType &&
                 y.kind == Type::Kind::ClassType && y.entity == r.entity;
    }
    if (p.kind == Type::Kind::LvalueReference ||
        p.kind == Type::Kind::RvalueReference) {
        /* [temp.inst]/9: "If the function selected by overload resolution
           can be determined without instantiating a class template
           definition, it is unspecified whether that instantiation
           actually takes place".  Whether a referenced class is a base of
           the argument's needs the argument's class alone; the referenced
           one is completed where its constructors are looked at
           (reference_sequence; json's output_adapter<uint8_t> takes a
           basic_ostream<uint8_t> &, which does not instantiate) */
        if (!direct)
            require_complete(a.type);
        return reference_sequence(a, parameter, user_defined);
    }
    /* [ext:clang_atomic] an atomic object's value is of its value type
       (operand_value's conversion): the sequence is that value's */
    if (TypeIndex value = atomic_value_type(a.type)) {
        ExpressionMeaning read = a;
        read.type = QualifiedType::make(value, cv_none);
        read.category = ValueCategory::Prvalue;
        /* (an atomic object's read is no null pointer constant unless the
           object is a constant: C++03's [conv.ptr]/1 asks) */
        if (read.evaluation != Constness::Constant)
            read.evaluation = Constness::NotConstant;
        return implicit_conversion_sequence(read, parameter, user_defined);
    }
    /* ... and an atomic parameter is initialized as an object of its
       value type (initialize_with): the sequence is to that type; one of
       class type only from that class */
    if (p.kind == Type::Kind::Atomic) {
        QualifiedType value =
            QualifiedType::make(p.operand.unqualified(), parameter.cv());
        if (type_table[value.unqualified()].kind == Type::Kind::ClassType &&
            a.type.unqualified() != value.unqualified())
            return of_form(Sequence::Form::Bad);
        return implicit_conversion_sequence(a, value, user_defined);
    }
    require_complete(parameter);
    require_complete(a.type);
    if (p.kind == Type::Kind::ClassType)
        return class_sequence(a, parameter, user_defined);
    const struct Type y = type_table[a.type.unqualified()];
    if (y.kind == Type::Kind::ClassType) {
        /* to a type that is no class: by a conversion function of the
           argument's class ([over.ics.user]/2: "The second standard
           conversion sequence converts the result of the user-defined
           conversion to the target type") */
        if (!user_defined)
            return of_form(Sequence::Form::Bad);
        /* [expr.prim.lambda.closure]/8: a generic lambda without a
           lambda-capture converts to a pointer to function of its
           parameter count by the conversion function template */
        if (p.kind == Type::Kind::Pointer && y.entity &&
            entity_table[y.entity].details().lambda &&
            entity_table[y.entity].member_count == 0 &&
            entity_table[y.entity].details().call_operator) {
            const sema::Declared call =
                declared_of(entity_table[y.entity].details().call_operator);
            const struct Type &to = type_table[p.operand.unqualified()];
            if (entity_table[call].kind == Entity::Kind::TemplateEntity &&
                entity_table[call].template_record &&
                to.kind == Type::Kind::Function && !to.variadic) {
                const FunctionTemplate &f =
                    function_templates[entity_table[call].template_record];
                const struct Type &pattern =
                    type_table[entity_table[f.entity].type.unqualified()];
                if (pattern.kind == Type::Kind::Function && !pattern.variadic &&
                    pattern.parameter_count == to.parameter_count) {
                    Sequence made = of_form(Sequence::Form::UserDefined);
                    made.function = call.index();
                    return made;
                }
            }
        }
        return user_defined_conversion(a, parameter, false);
    }
    return standard_conversion_sequence(a, parameter);
}

/*
 * [over.match.funcs]/4: "For non-static member functions, the type of the
 * implicit object parameter is "lvalue reference to cv X" for functions
 * declared without a ref-qualifier ... where X is the class of which the
 * function is a member and cv is the cv-qualification on the member
 * function declaration. ... For static member functions, the implicit
 * object parameter is considered to match any object (since if the function
 * is selected, the object is discarded)."  /5: "even if the implicit object
 * parameter is not const-qualified, an rvalue can be bound to the
 * parameter as long as in all other respects the argument can be converted
 * to the type of the implicit object parameter."
 */
SemanticAnalysis::ConversionSequence
SemanticAnalysis::object_sequence(const ExpressionMeaning &object,
                                  sema::Function f) const
{
    const Entity &x = entity_table[f];
    Sequence s = of_form(Sequence::Form::Standard);
    if (!x.nonstatic_member) {
        s.any_object = true;
        return s;
    }
    /* ([ext:microsoft_unaligned] [impl.clang] whatever __unaligned) */
    if (object.type.cv().without(x.member_cv | cv_unaligned))
        return of_form(Sequence::Form::Bad);
    s.reference = true;
    s.implicit_object = true;
    s.binds_rvalue = object.category != ValueCategory::Lvalue;
    /* [over.match.funcs]/4: the type of the implicit object parameter of a
       function with a ref-qualifier is "lvalue reference to cv X" for &
       and "rvalue reference to cv X" for &&; /5: only a function declared
       without a ref-qualifier binds an rvalue to a non-const parameter */
    if (x.member_ref == RefQualifier::Lvalue) {
        if (s.binds_rvalue &&
            (!x.member_cv.has(cv_const) || x.member_cv.has(cv_volatile)))
            return of_form(Sequence::Form::Bad);
        /* [over.ics.rank]/3.2.3 applies to it */
        s.implicit_object = false;
    }
    if (x.member_ref == RefQualifier::Rvalue) {
        if (!s.binds_rvalue)
            return of_form(Sequence::Form::Bad);
        s.rvalue_reference = true;
        s.implicit_object = false;
    }
    s.target =
        QualifiedType::make(object.type.unqualified(), object_cv(x.member_cv));
    const sema::Class c =
        class_of(type_table[object.type.unqualified()].entity);
    /* [over.match.funcs]/4: "For non-conversion functions introduced by a
       using-declaration into a derived class, the function is considered
       to be a member of the derived class for the purpose of defining the
       type of the implicit object parameter": the class the name is found
       in */
    sema::Scope owner = x.enclosing;
    /* [over.match.funcs]/4: "For conversion functions, the function is
       considered to be a member of the class of the implied object
       argument for the purpose of defining the type of the implicit object
       parameter": a base's one takes the derived class's object as it
       is, no derived-to-base conversion ranks it below the derived
       class's own */
    if (x.conversion_function)
        owner = c.scope();
    if (c.scope() != owner && x.name && !x.conversion_function &&
        is_class_entity(owner) && is_class_entity(c.scope())) {
        LookupResult found = lookup_qualified(c, x.name, LookupFilter::Any);
        sema::Scope in = found.found_in;
        /* (member function templates' name is an entity held in its class) */
        if (found.unknown_entity)
            in = entity_table[found.unknown_entity].enclosing;
        if (in != owner && is_class_entity(in))
            owner = in;
    }
    if (c.scope() != owner) {
        s.identity = false;
        s.rank = 2;
        s.base_from = c;
        s.base_to = owner.to_class();
    }
    return s;
}

} // namespace cplusplus
