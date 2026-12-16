/*
 * operator-candidates.cpp: [over.match.oper] Operators in expressions.
 *
 * [over.match.oper]/1: "If no operand of an operator in an expression has a
 * type that is a class or an enumeration, the operator is assumed to be a
 * built-in operator and interpreted according to [expr.compound]."  /2: "If
 * either operand has a type that is a class or an enumeration, a
 * user-defined operator function might be declared that implements this
 * operator or a user-defined conversion can be necessary to convert the
 * operand to a type that is appropriate for a built-in operator.  In this
 * case, overload resolution is used to determine which operator function or
 * built-in operator is to be invoked to implement the operator."
 *
 * Built-in candidates ([over.built]) for an operand of a class with
 * conversion functions are not formed: such an operand is not supported,
 * but for ! && || when no operator function is a candidate (their
 * operands are then contextually converted to bool, not analysed here);
 * for an operand of another class none is viable; for an
 * operand of enumeration type one may be, and an operator function is
 * chosen only where it is better than every built-in candidate could be.
 * C++20's rewritten candidates (/3.4) are those of operator== and
 * operator<=>; a rewritten x @ y is (x <=> y) @ 0 of a three-way
 * comparison whose result is of arithmetic type (<compare>'s types are not
 * analysed).
 */
#include "../../cplusplus-internal.h"
#include "frontend/cplusplus/sema.h"
#include "frontend/cplusplus/sema/enum.h"

namespace cplusplus
{

namespace
{

bool is_comparison(PreprocessingOpOrPunc op)
{
    switch (op) {
    case PreprocessingOpOrPunc::EqualEqual:
    case PreprocessingOpOrPunc::ExclamationEqual:
    case PreprocessingOpOrPunc::Less:
    case PreprocessingOpOrPunc::Greater:
    case PreprocessingOpOrPunc::LessEqual:
    case PreprocessingOpOrPunc::GreaterEqual:
    /* [over.built]/19: <=> has the relational operators' built-in
       candidates (arithmetic, enumeration and pointer operands), of a
       comparison category type */
    case PreprocessingOpOrPunc::Spaceship:
        return true;
    default:
        return false;
    }
}

/* the pointer type a comparison's operand of type t has (an array's
   element pointer, [conv.array]); none for another type */
QualifiedType compared_pointer_type(Types &table, QualifiedType t)
{
    const struct Type r = table[t.unqualified()];
    if (r.kind == Type::Kind::Pointer)
        return QualifiedType::make(t.unqualified(), cv_none);
    if (r.kind == Type::Kind::Array)
        return QualifiedType::make(table.pointer_to(r.operand), cv_none);
    return {};
}

} // namespace

/* [over.match.best]/2, [over.built]/16: whether bool operator@(T, T) of
   two operands of one enumeration type T, an exact match for both, is
   better than every candidate: each converts an operand by more than an
   exact match, and none has the parameter-type-list (T, T)
   ([over.match.oper]/3.3.4) */
bool SemanticAnalysis::builtin_comparison_beats_all(
    const OwnedArray<ExpressionMeaning> &operands,
    const OwnedArray<OverloadCandidate> &candidates)
{
    TypeIndex enumeration = operands[0].type.unqualified();
    if (type_table[enumeration].kind != Type::Kind::Enumeration ||
        operands[1].type.unqualified() != enumeration || candidates.empty())
        return false;
    for (const OverloadCandidate &k : candidates) {
        const struct Type &f = type_table[k.type.unqualified()];
        if (k.member || k.template_index || f.kind != Type::Kind::Function ||
            f.parameter_count != 2)
            return false;
        CheckedSpan<const QualifiedType> parameters =
            type_table.parameters(k.type.unqualified());
        bool exact = true;
        for (size_t i = 0; i < 2; i++) {
            size_t argument = i;
            if (k.reversed)
                argument = 1 - i;
            ConversionSequence s = implicit_conversion_sequence(
                operands[argument], parameters[i], true);
            if (s.kind == ConversionSequence::Form::Unknown)
                return false;
            exact = exact && s.kind == ConversionSequence::Form::Standard &&
                    s.rank == 0;
        }
        if (exact)
            return false;
    }
    return true;
}

/* whether class c may convert to a built-in candidate's parameter type:
   [over.built] has no class-typed parameters, and a conversion function to
   a class type ([over.best.ics]/4: no second user-defined conversion)
   never makes one viable, a base class's included.  A template conversion
   function is not analysed: assumed to convert.  An explicit conversion
   function ([class.conv.fct]/2) is no implicit conversion of a built-in
   candidate's parameter ([over.best.ics]), unless explicit_counts */
bool SemanticAnalysis::converts_to_non_class(EntityIndex c,
                                             bool explicit_counts)
{
    if (entity_table[c].kind != Entity::Kind::ClassType)
        return true;
    /* [class.conv.fct]/1, [class.member.lookup]: the conversion functions of
       a base class are the derived class's; each base's are looked at the
       same way (a derived class's function that hides a base's of the same
       type is not told apart: assumed to convert) */
    for (EntityIndex base_index : bases_of(c))
        if (converts_to_non_class(
                type_table[entity_table[base_index].type.unqualified()].entity,
                explicit_counts))
            return true;
    for (EntityIndex overload : overloads_of(own_conversion_functions(c))) {
        if (!entity_table[overload].conversion_function) {
            if (explicit_counts || !member_function_template_of(overload) ||
                implicit_conversion_template(overload))
                return true;
            continue;
        }
        if (entity_table[overload].explicit_ && !explicit_counts)
            continue;
        QualifiedType to = conversion_function_result(overload).type;
        if (type_table[to.unqualified()].kind != Type::Kind::ClassType)
            return true;
    }
    return false;
}

/* the scoped enumeration type of other, if a non-explicit conversion
   function of fns yields it; none (0) otherwise */
QualifiedType
SemanticAnalysis::scoped_enumeration_among(const OwnedArray<EntityIndex> &fns,
                                           QualifiedType other)
{
    if (!scoped_enumeration(other))
        return {};
    const QualifiedType wanted =
        QualifiedType::make(other.unqualified(), cv_none);
    for (EntityIndex f : fns) {
        if (entity_table[f].explicit_)
            continue;
        const QualifiedType yields = conversion_function_result(f).type;
        if (QualifiedType::make(yields.unqualified(), cv_none) == wanted)
            return wanted;
    }
    return {};
}

/* [over.built]: whether a class operand among arguments has a conversion
   function whose result converts to type `to` by a standard conversion
   sequence, or its conversion functions are not all known (analysis then
   assumes it does): a built-in candidate with a parameter of type `to` may
   be viable through it */
bool SemanticAnalysis::class_operands_convert_to(
    const OwnedArray<ExpressionMeaning> &arguments, QualifiedType to)
{
    for (const ExpressionMeaning &a : arguments) {
        const struct Type &t = type_table[a.type.unqualified()];
        if (t.kind != Type::Kind::ClassType)
            continue;
        OwnedArray<EntityIndex> fns, templates;
        if (!visible_conversion_functions(t.entity, fns, templates) ||
            !templates.empty())
            return true;
        for (EntityIndex f : fns) {
            if (entity_table[f].explicit_)
                continue;
            ConversionSequence seq = implicit_conversion_sequence(
                conversion_function_result(f), to, false);
            if (seq.kind == ConversionSequence::Form::Standard ||
                seq.kind == ConversionSequence::Form::Unknown)
                return true;
        }
    }
    return false;
}

/* [over.call.object]/2: "for each non-explicit conversion function ...
   of the form operator conversion-type-id () cv-qualifier ref-qualifier
   ... where conversion-type-id denotes the type "pointer to function of
   (P1, ..., Pn) returning R" ... a surrogate call function" is a
   candidate.  Those whose function takes count arguments
   ([over.match.viable]/2, no default arguments in a function type) and
   whose implicit object parameter binds the object ([over.match.funcs]/4,
   /5: a ref-qualifier & binds an lvalue, or an rvalue to a const&, &&
   an rvalue; a cv-qualifier-seq at least the object's) are viable; the
   arguments' conversions are not compared here */
QualifiedType SemanticAnalysis::viable_surrogate_target(
    const ExpressionMeaning &object, size_t count, bool &several,
    const OwnedArray<ExpressionMeaning> &operands)
{
    several = false;
    EntityIndex c = type_table[object.type.unqualified()].entity;
    /* ([impl.clang] a conversion function template makes no surrogate
       call function: converts_to_callable) */
    OwnedArray<EntityIndex> fns, templates;
    if (!visible_conversion_functions(c, fns, templates)) {
        several = true;
        return {};
    }
    Qualifiers object_qualifiers = object_cv(object.type.cv());
    bool lvalue = object.category == ValueCategory::Lvalue;
    QualifiedType found;
    size_t viable = 0;
    for (EntityIndex f : fns) {
        const Entity &x = entity_table[f];
        if (x.explicit_)
            continue;
        ExpressionMeaning result = conversion_function_result(f);
        const struct Type &t = type_table[result.type.unqualified()];
        if (t.kind == Type::Kind::LvalueReference ||
            t.kind == Type::Kind::RvalueReference) {
            /* (a reference to function or to pointer to function: not
               analysed) */
            several = true;
            return {};
        }
        if (t.kind != Type::Kind::Pointer ||
            type_table[t.operand.unqualified()].kind != Type::Kind::Function)
            continue;
        const struct Type &fn = type_table[t.operand.unqualified()];
        if (count < fn.parameter_count ||
            (count > fn.parameter_count && !fn.variadic))
            continue;
        Qualifiers member = object_cv(x.member_cv);
        if ((member & object_qualifiers) != object_qualifiers)
            continue;
        if (x.member_ref == RefQualifier::Rvalue && lvalue)
            continue;
        if (x.member_ref == RefQualifier::Lvalue && !lvalue &&
            member != cv_const)
            continue;
        /* [over.match.viable]/3: an implicit conversion sequence for each
           argument to its parameter */
        bool converts = true;
        if (operands.size() == count + 1)
            for (uint32_t i = 0; i < fn.parameter_count && converts; i++)
                if (implicit_conversion_sequence(
                        operands[i + 1],
                        type_table.parameters(t.operand.unqualified())[i], true)
                        .kind == ConversionSequence::Form::Bad)
                    converts = false;
        if (!converts)
            continue;
        viable++;
        found = QualifiedType::make(result.type.unqualified(), cv_none);
    }
    if (viable > 1) {
        several = true;
        return {};
    }
    return found;
}

/* [over.call.object]/2: only a non-explicit conversion to a function
   pointer or function reference supplies a surrogate call candidate.  A
   conversion template or a class whose members are unknown may supply one. */
bool SemanticAnalysis::converts_to_callable(EntityIndex c) const
{
    const Entity &x = entity_table[c];
    if (x.kind != Entity::Kind::ClassType)
        return true;
    for (EntityIndex base : bases_of(x))
        if (converts_to_callable(
                type_table[entity_table[base].type.unqualified()].entity))
            return true;
    for (EntityIndex overload : overloads_of(own_conversion_functions(c))) {
        if (!entity_table[overload].conversion_function) {
            /* [impl.clang] a conversion function template makes no
               surrogate call function ([over.call.object]/2 lists the
               conversion functions of the form operator
               conversion-type-id (), clang takes no template: gmock's
               DoDefaultAction, whose operator Action<F>() is one, is not
               callable in std::function's constraint) */
            if (member_function_template_of(overload))
                continue;
            return true;
        }
        if (entity_table[overload].explicit_)
            continue;
        ExpressionMeaning value = conversion_function_result(overload);
        const struct Type &to = type_table[value.type.unqualified()];
        if (to.kind == Type::Kind::Function &&
            value.category != ValueCategory::Prvalue)
            return true;
        if (to.kind == Type::Kind::Pointer &&
            type_table[to.operand.unqualified()].kind == Type::Kind::Function)
            return true;
    }
    return false;
}

/*
 * [over.match.best]/1: of the non-explicit conversion functions of a class,
 * all yielding pointers to one type, the one whose cv-qualifiers are the
 * object's, when the others add them to the pointee: each built-in
 * candidate's argument converts through it (its object binding is the
 * best, [over.ics.rank]/3.2.6).  0 when the functions are not of that
 * shape.
 */
EntityIndex SemanticAnalysis::preferred_pointer_conversion(
    const OwnedArray<EntityIndex> &functions, Qualifiers object)
{
    Qualifiers cv = object_cv(object);
    EntityIndex preferred = {};
    for (EntityIndex f : functions) {
        if (entity_table[f].explicit_)
            continue;
        if (entity_table[f].member_ref != RefQualifier::None)
            return {};
        if (object_cv(entity_table[f].member_cv) != cv)
            continue;
        if (preferred)
            return {};
        preferred = f;
    }
    if (!preferred)
        return {};
    const struct Type best =
        type_table[conversion_function_result(preferred).type.unqualified()];
    if (best.kind != Type::Kind::Pointer)
        return {};
    for (EntityIndex f : functions) {
        if (entity_table[f].explicit_ || f == preferred)
            continue;
        /* (not viable for the object) */
        if ((object_cv(entity_table[f].member_cv) & cv) != cv)
            continue;
        const struct Type &r =
            type_table[conversion_function_result(f).type.unqualified()];
        if (r.kind != Type::Kind::Pointer ||
            r.operand.unqualified() != best.operand.unqualified() ||
            best.operand.cv().without(r.operand.cv()))
            return {};
    }
    return preferred;
}

/* whether object is of a class with a conversion to a vector whose other
   non-explicit conversion functions yield vectors or classes, none a type a
   built-in operator takes beside an arithmetic one; no conversion function
   template */
bool SemanticAnalysis::converts_to_vectors_only(QualifiedType object)
{
    const struct Type &o = type_table[object.unqualified()];
    if (o.kind != Type::Kind::ClassType)
        return false;
    OwnedArray<EntityIndex> functions, templates;
    if (!visible_conversion_functions(o.entity, functions, templates) ||
        !templates.empty())
        return false;
    bool vector = false;
    for (EntityIndex f : functions) {
        if (entity_table[f].explicit_)
            continue;
        Type::Kind k =
            type_table[conversion_function_result(f).type.unqualified()].kind;
        if (is_vector_kind(k))
            vector = true;
        else if (k != Type::Kind::ClassType)
            return false;
    }
    return vector;
}

/* whether no non-explicit conversion function of object's class (and no
   template) yields an arithmetic or enumeration type */
bool SemanticAnalysis::converts_to_no_arithmetic(QualifiedType object)
{
    const struct Type &o = type_table[object.unqualified()];
    if (o.kind != Type::Kind::ClassType || !o.entity ||
        entity_table[o.entity].kind != Entity::Kind::ClassType ||
        !entity_table[o.entity].details().size)
        return false;
    OwnedArray<EntityIndex> functions, templates;
    if (!visible_conversion_functions(o.entity, functions, templates) ||
        !templates.empty())
        return false;
    for (EntityIndex f : functions) {
        if (entity_table[f].explicit_)
            continue;
        Type::Kind k =
            type_table[conversion_function_result(f).type.unqualified()].kind;
        if (k != Type::Kind::Pointer && k != Type::Kind::PointerToMember &&
            k != Type::Kind::ClassType)
            return false;
    }
    return true;
}

bool SemanticAnalysis::subscript_has_no_builtin(QualifiedType object,
                                                QualifiedType index)
{
    const struct Type &o = type_table[object.unqualified()];
    Type::Kind other = type_table[index.unqualified()].kind;
    if (o.kind != Type::Kind::ClassType || other == Type::Kind::ClassType ||
        other == Type::Kind::Pointer || other == Type::Kind::Array)
        return false;
    OwnedArray<EntityIndex> functions, templates;
    if (!visible_conversion_functions(o.entity, functions, templates))
        return false;
    for (EntityIndex f : functions) {
        Type::Kind k =
            type_table[conversion_function_result(f).type.unqualified()].kind;
        if (!entity_table[f].explicit_ &&
            (k == Type::Kind::Pointer || k == Type::Kind::Array))
            return false;
    }
    return true;
}

/*
 * [over.call.object]/2: "for each non-explicit conversion function declared
 * in T or in a base class of T ... to pointer to function, ... a surrogate
 * call function".  Those of the closure types of captureless lambdas have
 * their function call operators' parameters, and the operator's object
 * binds without the surrogate's user-defined conversion
 * ([over.ics.rank]/3.3): when every conversion function of class c and its
 * bases is a closure's whose const function call operator is one of calls
 * (the candidates of c's operator()), no surrogate is the better candidate.
 */
bool SemanticAnalysis::call_surrogates_lose(
    EntityIndex c, const OwnedArray<EntityIndex> &calls) const
{
    const Entity &x = entity_table[c];
    if (x.kind != Entity::Kind::ClassType)
        return false;
    for (EntityIndex base_index : bases_of(x))
        if (!call_surrogates_lose(
                type_table[entity_table[base_index].type.unqualified()].entity,
                calls))
            return false;
    for (EntityIndex overload : overloads_of(own_conversion_functions(c))) {
        if (!entity_table[overload].conversion_function ||
            !x.details().lambda || !x.details().call_operator ||
            entity_table[x.details().call_operator].member_cv != cv_const)
            return false;
        bool visible = false;
        for (EntityIndex k : calls)
            if (k == x.details().call_operator)
                visible = true;
        if (!visible)
            return false;
    }
    return true;
}

bool SemanticAnalysis::converts_to_lvalue_reference(EntityIndex c) const
{
    if (entity_table[c].kind != Entity::Kind::ClassType)
        return true;
    for (EntityIndex base : bases_of(c))
        if (converts_to_lvalue_reference(
                type_table[entity_table[base].type.unqualified()].entity))
            return true;
    for (EntityIndex f : overloads_of(own_conversion_functions(c))) {
        if (!entity_table[f].conversion_function)
            return true;
        /* (the result's type is the referenced type, its category lvalue) */
        if (conversion_function_result(f).category == ValueCategory::Lvalue)
            return true;
    }
    return false;
}

/* whether one of the functions from head is a copy or move assignment
   operator of its class: what a derived class's implicit one calls, and
   stands for it among the candidates */
bool SemanticAnalysis::declares_assignment_of_itself(EntityIndex head) const
{
    for (EntityIndex f : overloads_of(head)) {
        EntityIndex c = entity_table[f].enclosing;
        if (entity_table[f].kind == Entity::Kind::Function &&
            (copy_assignment_operator(f, c) || move_assignment_operator(f, c)))
            return true;
    }
    return false;
}

/* whether an unqualified lookup is unknown only because it found functions
   of several namespaces (declared: what it collected) */
bool SemanticAnalysis::functions_of_several_namespaces(
    const LookupResult &found, const OwnedArray<EntityIndex> &declared) const
{
    if (!found.unknown || found.ambiguous || found.unknown_entity ||
        declared.empty())
        return false;
    bool apart = false;
    for (EntityIndex d : declared) {
        if (entity_table[d].kind != Entity::Kind::Function ||
            !is_namespace(entity_table[d].enclosing))
            return false;
        apart = apart || entity_table[d].enclosing !=
                             entity_table[declared[0]].enclosing;
    }
    return apart;
}

AnalysisResult
SemanticAnalysis::overloaded_operator(SyntaxRef n, TokenIndex at,
                                      PreprocessingOpOrPunc op, bool postfix,
                                      const OwnedArray<SyntaxElement> &syntax,
                                      OwnedArray<ExpressionMeaning> &operands,
                                      bool &handled, ExpressionMeaning &m)
{
    handled = false;
    bool any_class = false, any_enumeration = false;
    for (const ExpressionMeaning &e : operands) {
        Type::Kind k = type_table[e.type.unqualified()].kind;
        if (k == Type::Kind::ClassType)
            any_class = true;
        if (k == Type::Kind::Enumeration)
            any_enumeration = true;
    }
    if (!any_class && !any_enumeration)
        return AnalysisResult::WellFormed;
    /* ([impl.clang] clang reports "exceeded maximum depth" for a default
       template argument whose operator needs the template's own candidates:
       SemaTemplate/stack-exhaustion.cpp) */
    if (overloaded_operator_depth >= 64)
        return not_supported_because(
            n, "over.match.oper",
            "overloaded operators nested 64 deep or more in their candidates");
    struct DepthGuard {
        unsigned &depth;
        explicit DepthGuard(unsigned &d) : depth(d)
        {
            depth++;
        }
        ~DepthGuard()
        {
            depth--;
        }
    } guard(overloaded_operator_depth);
    /* [temp.inst]/2: the members the candidates come from: a specialization
       named only is defined here */
    /* ([over.call.object]/1: a call's candidates are the object's class's
       function call operators and surrogates, none from the arguments'
       classes, which stay incomplete: overload-call.cpp's
       c(make<int()>()) with U<int()> & [impl.clang]) */
    for (size_t i = 0; i < operands.size(); i++)
        if (i == 0 || op != PreprocessingOpOrPunc::LeftParenthesis)
            require_complete(operands[i].type);
    /* an operand of a class with conversion functions: built-in candidates
       ([over.built]) may be viable, which are not formed.  ! && || go on
       here only to find whether an operator function is a candidate:
       with one, not supported (below); with none, their operands are
       contextually converted to bool ([over.match.oper]/7,
       [expr.unary.op]/9, [expr.log.and]/1, [expr.log.or]/1) by the
       built-in operator, not by this function */
    bool logical = op == PreprocessingOpOrPunc::Exclamation ||
                   op == PreprocessingOpOrPunc::AmpersandAmpersand ||
                   op == PreprocessingOpOrPunc::BarBar;
    bool converts = false;
    if (op == PreprocessingOpOrPunc::LeftParenthesis) {
        const struct Type &t = type_table[operands[0].type.unqualified()];
        if (t.kind == Type::Kind::ClassType)
            converts = converts_to_callable(t.entity);
    } else {
        for (const ExpressionMeaning &e : operands) {
            const struct Type &t = type_table[e.type.unqualified()];
            if (t.kind == Type::Kind::ClassType &&
                converts_to_non_class(t.entity, logical))
                converts = true;
        }
    }
    /* [over.call.object]/2: a captureless lambda's surrogate call function
       ([expr.prim.lambda.closure]/7) has its const function call
       operator's parameters, and the operator's object binds without the
       surrogate's user-defined conversion ([over.ics.rank]/3.3): never the
       better candidate */
    if (converts && op == PreprocessingOpOrPunc::LeftParenthesis) {
        const struct Type &t = type_table[operands[0].type.unqualified()];
        if (t.kind == Type::Kind::ClassType &&
            entity_table[t.entity].details().lambda &&
            (entity_table[entity_table[t.entity].details().call_operator]
                     .member_cv == cv_const ||
             !entity_table[entity_table[t.entity].details().call_operator]
                  .nonstatic_member)) {
            /* (a static function call operator, P1169R4, has no object) */
            converts = false;
        } else if (t.kind == Type::Kind::ClassType &&
                   entity_table[t.entity].kind == Entity::Kind::ClassType) {
            /* a class derived from closure types (the "overloaded"
               visitor): the same for each, when the class's function call
               operators include theirs */
            LookupResult found = lookup_qualified(t.entity, operator_name(op),
                                                  LookupFilter::Any);
            if (found.entity && !found.ambiguous && !found.unknown) {
                OwnedArray<EntityIndex> calls;
                overload_set(found.entity, calls);
                if (call_surrogates_lose(t.entity, calls))
                    converts = false;
            } else if (!found.entity && !found.ambiguous && found.unknown &&
                       found.unknown_entity &&
                       member_function_template_of(found.unknown_entity)) {
                /* the same where the class also has member templates (a
                   generic closure's): the functions beside them are the
                   held name's */
                OwnedArray<EntityIndex> calls;
                EntityIndex own =
                    entity_table.find(t.entity, operator_name(op));
                for (const TemplateNameFunction &x : template_name_functions)
                    if (own && x.name == own)
                        calls.append(x.function);
                if (!calls.empty() && call_surrogates_lose(t.entity, calls))
                    converts = false;
            }
        }
    }
    /* [over.match.oper]/3.3, [over.built]: the built-in candidates of = are
       operator=(L VQ &, R) of arithmetic or pointer L; no conversion binds
       the class left operand to a reference to one ([over.match.oper]/4,
       [over.ics.ref]), so none is viable */
    if (converts && op == PreprocessingOpOrPunc::Equal &&
        type_table[operands[0].type.unqualified()].kind ==
            Type::Kind::ClassType)
        converts = false;
    /* [over.built]/3-4, /18-19: ++ -- and the compound assignments'
       built-in candidates take their left operand by L VQ &: a class
       operand whose conversion functions return no lvalue reference binds
       to none, so only the right operand can make one viable */
    if (converts && !logical &&
        type_table[operands[0].type.unqualified()].kind ==
            Type::Kind::ClassType) {
        switch (op) {
        case PreprocessingOpOrPunc::PlusPlus:
        case PreprocessingOpOrPunc::MinusMinus:
        case PreprocessingOpOrPunc::PlusEqual:
        case PreprocessingOpOrPunc::MinusEqual:
        case PreprocessingOpOrPunc::StarEqual:
        case PreprocessingOpOrPunc::SlashEqual:
        case PreprocessingOpOrPunc::PercentEqual:
        case PreprocessingOpOrPunc::LessLessEqual:
        case PreprocessingOpOrPunc::GreaterGreaterEqual:
        case PreprocessingOpOrPunc::AmpersandEqual:
        case PreprocessingOpOrPunc::CaretEqual:
        case PreprocessingOpOrPunc::BarEqual:
            if (!converts_to_lvalue_reference(
                    type_table[operands[0].type.unqualified()].entity)) {
                converts = false;
                for (size_t i = 1; i < operands.size(); i++) {
                    const struct Type &t =
                        type_table[operands[i].type.unqualified()];
                    if (t.kind == Type::Kind::ClassType &&
                        converts_to_non_class(t.entity, false))
                        converts = true;
                }
            }
            break;
        default:
            break;
        }
    }
    /* [over.built]: a built-in binary operator (other than , and ->*) requires
       every class-type operand to convert to a non-class type; if any class
       operand cannot, no built-in candidate is viable */
    if (converts && operands.size() == 2 &&
        op != PreprocessingOpOrPunc::Comma &&
        op != PreprocessingOpOrPunc::ArrowStar) {
        for (const ExpressionMeaning &operand : operands) {
            const struct Type &t = type_table[operand.type.unqualified()];
            if (t.kind == Type::Kind::ClassType &&
                !converts_to_non_class(t.entity, logical)) {
                converts = false;
                break;
            }
        }
    }
    /* [over.match.oper], Table 15: a=b, a[b] and (by [over.call.object]) a(b)
       have member candidates alone: a of class type */
    bool member_only = op == PreprocessingOpOrPunc::Equal ||
                       op == PreprocessingOpOrPunc::LeftBracket ||
                       op == PreprocessingOpOrPunc::LeftParenthesis ||
                       op == PreprocessingOpOrPunc::Arrow;
    /* a prefix unary operator: the built-in candidates' only argument needs a
       user-defined conversion, so a user-defined candidate whose parameter
       takes the operand by a standard conversion beats them all (checked
       below once it is chosen) */
    bool unary_prefix = operands.size() == 1 && !postfix;
    bool subscript =
        op == PreprocessingOpOrPunc::LeftBracket && operands.size() == 2;
    bool incdec = (op == PreprocessingOpOrPunc::PlusPlus ||
                   op == PreprocessingOpOrPunc::MinusMinus) &&
                  operands.size() == 1;
    bool modifying = incdec;
    switch (op) {
    case PreprocessingOpOrPunc::PlusEqual:
    case PreprocessingOpOrPunc::MinusEqual:
    case PreprocessingOpOrPunc::StarEqual:
    case PreprocessingOpOrPunc::SlashEqual:
    case PreprocessingOpOrPunc::PercentEqual:
    case PreprocessingOpOrPunc::LessLessEqual:
    case PreprocessingOpOrPunc::GreaterGreaterEqual:
    case PreprocessingOpOrPunc::AmpersandEqual:
    case PreprocessingOpOrPunc::CaretEqual:
    case PreprocessingOpOrPunc::BarEqual:
        modifying = operands.size() == 2;
        break;
    default:
        break;
    }
    if (op == PreprocessingOpOrPunc::Equal &&
        type_table[operands[0].type.unqualified()].kind !=
            Type::Kind::ClassType)
        return AnalysisResult::WellFormed;
    /* [over.call.object]/2-3: a call on an object whose class converts to
       a function pointer has surrogate call functions besides its
       operator()s: decided below, once the operator()s are known */
    bool surrogates = converts &&
                      op == PreprocessingOpOrPunc::LeftParenthesis &&
                      !unary_prefix;
    if (surrogates)
        converts = false;
    if (converts && !logical && !unary_prefix && !incdec &&
        (operands.size() != 2 || (member_only && !subscript)))
        return not_supported_because(n, "over.built",
                                     "a class conversion for a member-only "
                                     "or non-binary built-in operator");
    if (member_only && !(subscript && converts) &&
        type_table[operands[0].type.unqualified()].kind !=
            Type::Kind::ClassType)
        return AnalysisResult::WellFormed;
    if (operators_held && operator_may_be_held(op)) {
        /* (the detail names the first declaration not analysed that may
           declare an operator function: --why follows it) */
        char at2[256] = "a declaration not analysed";
        if (operators_held_at) {
            SourcePosition where = tokens.position(operators_held_at);
            snprintf(at2, sizeof at2,
                     "an operator function may be declared by the "
                     "declaration at %s:%u:%u, not analysed",
                     where.file_name, where.line, where.column);
        }
        AnalysisResult refused =
            not_supported_because(n, "over.match.oper", at2);
        unsupported[unsupported.size() - 1].holder = operators_holder;
        unsupported[unsupported.size() - 1].follows_error =
            !operators_held_unknown;
        return refused;
    }
    OwnedArray<OverloadCandidate> candidates;
    auto stripped = [&](QualifiedType t) {
        const struct Type &r = type_table[t.unqualified()];
        if (r.kind == Type::Kind::LvalueReference ||
            r.kind == Type::Kind::RvalueReference)
            t = r.operand;
        return t.unqualified();
    };
    /* the candidates named name for the operands, in their order or (for a
       synthesized candidate) reversed */
    auto collect = [&](uint32_t name, bool rewritten,
                       bool reversed) -> AnalysisResult {
        size_t count = operands.size();
        auto operand = [&](size_t i) -> const ExpressionMeaning & {
            if (reversed)
                return operands[count - 1 - i];
            return operands[i];
        };
        /* /3.1: "If T1 is a complete class type or a class currently being
           defined, the set of member candidates is the result of the
           qualified lookup of T1::operator@ ([over.call.func]); otherwise,
           the set of member candidates is empty." */
        OwnedArray<EntityIndex> members, others;
        bool explicit_object_members = false;
        const struct Type &t1 = type_table[operand(0).type.unqualified()];
        bool members_looked_up = t1.kind == Type::Kind::ClassType;
        if (members_looked_up) {
            EntityIndex c = t1.entity;
            require_complete(c);
            /* (incomplete and not being defined: no member candidates) */
            if (entity_table[c].kind == Entity::Kind::ClassType &&
                !entity_table[c].defined && !entity_table[c].details().size)
                members_looked_up = false;
        }
        if (members_looked_up) {
            EntityIndex c = t1.entity;
            /* ([temp.inst]/1: a specialization whose implicit
               instantiation this declaration found ill-formed) */
            InstantiationRef made = entity_table[c].instantiation;
            if (entity_table[c].kind != Entity::Kind::ClassType && made &&
                instantiations[made].class_ill_formed &&
                instantiations[made].failed_in == current_declaration)
                return ill_formed(n,
                                  "the class specialization of the operand is "
                                  "ill-formed",
                                  "temp.inst");
            if (entity_table[c].kind != Entity::Kind::ClassType ||
                !entity_table[c].details().size)
                return not_supported_because(
                    n, "over.match.oper",
                    "an operator on a left operand class that is incomplete or "
                    "not a plain class");
            LookupResult found = lookup_qualified(c, name, LookupFilter::Any);
            /* [class.copy.assign]/2, /5, [class.member.lookup]: a class has
               a copy assignment operator, declared or implicit, which hides
               its bases' operator= (but for one a using-declaration brings
               in): the implicit one is no entity, so the base's would be
               found */
            if (op == PreprocessingOpOrPunc::Equal && found.found_in &&
                found.found_in != c && !entity_table.find(c, name) &&
                (!declares_assignment_of_itself(found.entity) ||
                 assigned_bitwise(c)))
                found = LookupResult{};
            EntityIndex templates = {};
            if (found.unknown && !found.ambiguous && !found.entity &&
                member_function_template_of(found.unknown_entity))
                templates = found.unknown_entity;
            else if (found.entity && !found.ambiguous)
                templates = member_templates_of(found.entity);
            /* [over.match.funcs]/4 (C++23): the member functions with an
               explicit object parameter take every operand as an
               argument, as non-member candidates do */
            bool explicit_members = false, implicit_members = false;
            if (templates) {
                OwnedArray<TemplateRef> group;
                function_template_overloads(templates, group);
                for (TemplateRef g : group) {
                    if (entity_table[function_templates[g].entity]
                            .explicit_object)
                        explicit_members = true;
                    else
                        implicit_members = true;
                }
            }
            for (EntityIndex overload : overloads_of(found.entity)) {
                if (entity_table[overload].explicit_object)
                    explicit_members = true;
                else
                    implicit_members = true;
            }
            if (explicit_members && implicit_members)
                return not_supported_because(
                    n, "over.match.funcs",
                    "member operators with and without an explicit object "
                    "parameter in one set");
            explicit_object_members = explicit_members;
            if (templates) {
                /* [temp.mem]/1: member operator function templates, their
                   specializations deduced from the other operands
                   ([temp.over]/1) member candidates */
                OwnedArray<ExpressionMeaning> rest;
                size_t first_operand = 1;
                if (explicit_members)
                    first_operand = 0;
                for (size_t i = first_operand; i < count; i++)
                    rest.append(operand(i));
                if (postfix)
                    rest.append(integer_constant(FundamentalType::Int, 0, at));
                size_t first = candidates.size();
                VTRY(r, member_template_candidates(
                            n, templates, !explicit_members,
                            {rest.data(), rest.size()}, candidates));
                for (size_t i = first; i < candidates.size(); i++) {
                    candidates[i].rewritten = rewritten;
                    candidates[i].reversed = reversed;
                }
            } else if (found.unknown || found.ambiguous) {
                return not_supported_because(
                    n, "over.match.oper",
                    "an operator whose member lookup is unknown or ambiguous");
            }
            if (!found.entity && templates) {
                /* the functions a held name of member templates also has
                   (a base's a using-declaration introduced beside the
                   templates of another base) are on its record of them */
                EntityIndex own = entity_table.find(c, name);
                for (const TemplateNameFunction &x : template_name_functions)
                    if (x.name == own && own)
                        members.append(x.function);
            }
            if (found.entity) {
                if (entity_table[found.entity].kind != Entity::Kind::Function ||
                    (!entity_table[found.entity].nonstatic_member &&
                     !entity_table[found.entity].explicit_object &&
                     op != PreprocessingOpOrPunc::LeftParenthesis &&
                     op != PreprocessingOpOrPunc::LeftBracket))
                    return not_supported_because(
                        n, "over.match.oper",
                        "a member operator name that is not a usable member "
                        "function");
                overload_set(found.entity, members);
                if (op == PreprocessingOpOrPunc::Equal &&
                    !entity_table.find(c, name)) {
                    /* [class.copy.assign]/2, [class.member.lookup]/6: every
                       class has a copy assignment operator declared in it
                       (implicitly if not explicitly), which hides any
                       operator= inherited from a base class unless brought
                       in by a using-declaration. */
                    if (found.found_in != c)
                        members.clear();
                    else
                        remove_hidden_assignments(c, members);
                }
            }
        }
        /* /3.2: "The set of non-member candidates is the result of the
           unqualified lookup of operator@ in the context of the expression
           according to the usual rules for name lookup in unqualified
           function calls ([basic.lookup.argdep]) except that all member
           functions are ignored." */
        if (member_only) {
            function_candidates(members, !explicit_object_members, candidates);
            return AnalysisResult::WellFormed;
        }
        /* /3.2's condition on a non-member candidate's type when no operand
           has a class type (quoted below) */
        auto takes_enumeration = [&](QualifiedType function) {
            const struct Type &f = type_table[function.unqualified()];
            CheckedSpan<const QualifiedType> parameters =
                type_table.parameters(function.unqualified());
            for (size_t i = 0; i < count && i < f.parameter_count; i++)
                if (type_table[operand(i).type.unqualified()].kind ==
                        Type::Kind::Enumeration &&
                    stripped(parameters[i]) == operand(i).type.unqualified())
                    return true;
            return false;
        };
        OwnedArray<EntityIndex> declared;
        collected_names = declared;
        LookupResult found = lookup_unqualified(name, LookupFilter::NonMembers);
        collected_names = none_value;
        /* [namespace.udir]/6: functions of several namespaces are one
           overload set */
        bool several = functions_of_several_namespaces(found, declared);
        /* [temp.over]/1: operator function templates by that name, whose
           specializations deduced from the operands are candidates too */
        OwnedArray<EntityIndex> held_names;
        if (found.unknown && !found.ambiguous &&
            function_template_of(found.unknown_entity))
            held_names.append(found.unknown_entity);
        else if ((found.unknown && !several) || found.ambiguous) {
            AnalysisResult refused = not_supported_because(
                n, "over.match.oper",
                "an operator whose non-member lookup is unknown or ambiguous");
            if (found.unknown_entity)
                last_unsupported_held_by(found.unknown_entity);
            return refused;
        }
        OwnedArray<EntityIndex> set;
        if (several) {
            for (EntityIndex d : declared) {
                bool present = false;
                for (EntityIndex have : set)
                    present = present || have == d;
                if (!present)
                    set.append(d);
            }
        } else if (found.entity) {
            const Entity &x = entity_table[found.entity];
            /* (a block-scope using-declaration of the namespace's
               operator, which keeps argument-dependent lookup
               ([basic.lookup.argdep]/3: only a block-scope function
               declaration suppresses it): gtest's Message::operator<< with
               using ::operator<<) */
            bool block_using =
                !is_namespace(found.found_in) &&
                entity_table[found.found_in].kind != Entity::Kind::ClassType &&
                entity_table.bound_by_using(found.found_in, name);
            if (x.kind != Entity::Kind::Function ||
                !is_namespace(x.enclosing) ||
                (!is_namespace(found.found_in) && !block_using))
                return not_supported_because(
                    n, "over.match.oper",
                    "a non-member operator name that is not a namespace-scope "
                    "function");
            set.append(found.entity);
        }
        /* [namespace.udir]/6: an operator function template of a nominated
           namespace and functions of the scope the directive appears in
           are one overload set: the lookup is unknown for the template, but
           the functions it collected are candidates too */
        if (!held_names.empty()) {
            for (EntityIndex d : declared) {
                if (entity_table[d].kind != Entity::Kind::Function ||
                    !is_namespace(entity_table[d].enclosing))
                    continue;
                bool present = false;
                for (EntityIndex have : set)
                    present = present || have == d;
                if (!present)
                    set.append(d);
            }
        }
        OwnedArray<QualifiedType> types;
        for (const ExpressionMeaning &e : operands) {
            /* [basic.lookup.argdep]/3: an overload set named with a
               template-id: the function templates' parameter types are
               not looked at, only the template-arguments' */
            if (e.entity &&
                entity_table[e.entity].kind == Entity::Kind::Function &&
                entity_table[e.entity].instantiation) {
                const InstantiationRecord &q =
                    instantiations[entity_table[e.entity].instantiation];
                for (const auto &argument :
                     template_arguments.run(q.first_argument, q.argument_count))
                    if (argument.kind == TemplateArgument::KindT::Type)
                        types.append(argument.type);
                continue;
            }
            types.append(e.type);
        }
        EntityIndex known = {};
        if (!held_names.empty())
            known = held_names[0];
        EntityIndex incomplete_by = {};
        if (!argument_dependent_lookup(name, types, set, known, held_names,
                                       incomplete_by)) {
            AnalysisResult refused =
                not_supported_because(n, "basic.lookup.argdep",
                                      "an operator whose argument-dependent "
                                      "lookup could not be completed");
            last_unsupported_held_by(incomplete_by);
            return refused;
        }
        if (!held_names.empty()) {
            OwnedArray<TemplateRef> group;
            OwnedArray<EntityIndex> associated_classes, associated_spaces;
            if (!associated_namespaces(types, associated_classes,
                                       associated_spaces))
                return not_supported_because(
                    n, "basic.lookup.argdep",
                    "an operator whose associated namespaces could not be "
                    "determined");
            for (EntityIndex held : held_names) {
                OwnedArray<TemplateRef> one;
                function_template_overloads(held, one);
                for (TemplateRef t : one) {
                    const FunctionTemplate &entry = function_templates[t];
                    bool visible = !entry.hidden_friend;
                    if (entry.hidden_friend)
                        for (EntityIndex cls : associated_classes)
                            if (cls == entry.friend_class)
                                visible = true;
                    if (visible)
                        group.append(t);
                }
                inline_set_functions(held, set);
            }
            OwnedArray<ExpressionMeaning> in_order;
            for (size_t i = 0; i < count; i++)
                in_order.append(operand(i));
            if (postfix)
                in_order.append(integer_constant(FundamentalType::Int, 0, at));
            size_t first = candidates.size();
            VTRY(r, template_candidates(n, group,
                                        {in_order.data(), in_order.size()},
                                        candidates));
            size_t kept = first;
            for (size_t i = first; i < candidates.size(); i++) {
                /* /3.2 for a specialization too (as below): libc++'s
                   iterator operator+(difference_type, ...) is no candidate
                   of an enumeration's */
                if (!any_class && candidates[i].type.unqualified() &&
                    !takes_enumeration(candidates[i].type))
                    continue;
                candidates[kept] = candidates[i];
                candidates[kept].rewritten = rewritten;
                candidates[kept].reversed = reversed;
                kept++;
            }
            candidates.resize(kept);
        }
        for (EntityIndex e : set)
            overload_set(e, others);
        /* [temp.dep.candidate]/1: of the functions declared after the
           template, only argument-dependent lookup's are candidates, and
           only for a dependent expression.  Whether this one was is not
           known here: one of an associated namespace is a candidate marked
           late, which overload resolution takes only where no other
           function is viable */
        OwnedArray<EntityIndex> late;
        if (lookup_horizon && source_order.horizon == lookup_horizon) {
            /* [basic.lookup.argdep]/4: not templated, so nothing declared
               after the function is found, by either lookup */
            size_t kept = 0;
            for (EntityIndex e : others)
                if (!declared_after_source_order(e))
                    others[kept++] = e;
            others.resize(kept);
        } else if (found.past_horizon) {
            OwnedArray<EntityIndex> associated_classes, associated_spaces;
            if (!associated_namespaces(types, associated_classes,
                                       associated_spaces))
                return not_supported_because(
                    n, "basic.lookup.argdep",
                    "an operator whose associated namespaces could not be "
                    "determined");
            size_t kept = 0;
            size_t extra = 0;
            if (postfix)
                extra = 1;
            for (EntityIndex e : others) {
                /* [over.match.oper]/3.2 (below): without a class operand
                   it is no candidate, declared early or late */
                if (!any_class && !takes_enumeration(entity_table[e].type))
                    continue;
                /* [over.oper]: nor is one of another arity (the binary
                   operator& of a flag enumeration for a unary &) viable */
                if (type_table[entity_table[e].type.unqualified()]
                        .parameter_count != count + extra)
                    continue;
                uint32_t d = entity_table[e].first_declaration;
                if (entity_table[e].enclosing != found.found_in || !d ||
                    entity_table.declaration(d).node.first_token() <=
                        lookup_horizon) {
                    others[kept++] = e;
                    continue;
                }
                for (EntityIndex space : associated_spaces) {
                    if (space != found.found_in)
                        continue;
                    /* [over.ics.rank]/3.2: where the operator takes each
                       operand's own enumeration type by value, its exact
                       match beats the built-in candidate's promotion
                       (libstdc++'s operator& of _Ios_Fmtflags, declared
                       after __ostream_insert) */
                    bool exact = !any_class;
                    {
                        CheckedSpan<const QualifiedType> params =
                            type_table.parameters(
                                entity_table[e].type.unqualified());
                        for (size_t k = 0; k < count && exact; k++)
                            if (k >= params.size() ||
                                params[k].unqualified() !=
                                    operand(k).type.unqualified())
                                exact = false;
                    }
                    if (exact) {
                        others[kept++] = e;
                        continue;
                    }
                    /* a built-in candidate of an unscoped enumeration
                       would be the other viable one: not told apart */
                    for (size_t k = 0; k < count && !any_class; k++) {
                        if (unscoped_enumeration(operand(k).type))
                            return not_supported_because(
                                n, "temp.dep.candidate",
                                "an operator declared after the template in "
                                "an associated namespace");
                    }
                    /* an operand's class declared after the template can
                       only be a dependent expression's: the declaration
                       is argument-dependent lookup's, a candidate as any
                       other ([temp.dep.candidate]/1) */
                    bool dependent = false;
                    for (size_t k = 0; k < count; k++) {
                        const Type &t =
                            type_table[operand(k).type.unqualified()];
                        if (t.kind != Type::Kind::ClassType)
                            continue;
                        uint32_t first =
                            entity_table[t.entity].first_declaration;
                        if (first &&
                            entity_table.declaration(first).node.first_token() >
                                lookup_horizon)
                            dependent = true;
                    }
                    if (dependent)
                        others[kept++] = e;
                    else
                        late.append(e);
                }
            }
            others.resize(kept);
        }
        size_t first_member = candidates.size();
        function_candidates(members, !explicit_object_members, candidates);
        for (size_t i = first_member; i < candidates.size(); i++) {
            candidates[i].rewritten = rewritten;
            candidates[i].reversed = reversed;
        }
        /* "However, if no operand has a class type, only those non-member
           functions in the lookup set that have a first parameter of type T1
           or "reference to cv T1", when T1 is an enumeration type, or (if
           there is a right operand) a second parameter of type T2 or
           "reference to cv T2", when T2 is an enumeration type, are
           candidate functions." */
        for (EntityIndex e : others) {
            const Entity &x = entity_table[e];
            if (!any_class && !takes_enumeration(x.type))
                continue;
            OverloadCandidate c;
            c.function = e;
            c.type = x.type;
            c.rewritten = rewritten;
            c.reversed = reversed;
            candidates.append(c);
        }
        for (EntityIndex e : late) {
            OverloadCandidate c;
            c.function = e;
            c.type = entity_table[e].type;
            c.rewritten = rewritten;
            c.reversed = reversed;
            c.late = true;
            candidates.append(c);
        }
        return AnalysisResult::WellFormed;
    };
    AnalysisResult r = collect(operator_name(op), false, false);
    /* /3.4: "For the != operator ([expr.eq]), the rewritten candidates
       include all non-rewritten candidates for the expression x == y.  For
       the equality operators, the rewritten candidates also include a
       synthesized candidate, with the order of the two parameters reversed,
       for each non-rewritten candidate for the expression y == x." */
    bool rewrites = tokens.files.behavior.has(
                        LanguageFeature::ThreeWayComparisonOperator) &&
                    (op == PreprocessingOpOrPunc::EqualEqual ||
                     op == PreprocessingOpOrPunc::ExclamationEqual);
    uint32_t equality = operator_name(PreprocessingOpOrPunc::EqualEqual);
    if (r == AnalysisResult::WellFormed && rewrites &&
        op == PreprocessingOpOrPunc::ExclamationEqual)
        r = collect(equality, true, false);
    if (r == AnalysisResult::WellFormed && rewrites)
        r = collect(equality, true, true);
    /* "For the relational ([expr.rel]) operators, the rewritten candidates
       include all non-rewritten candidates for the expression x <=> y.  For
       the relational ([expr.rel]) and three-way comparison ([expr.spaceship])
       operators, the rewritten candidates also include a synthesized
       candidate, with the order of the two parameters reversed, for each
       non-rewritten candidate for the expression y <=> x." */
    bool three_way =
        tokens.files.behavior.has(
            LanguageFeature::ThreeWayComparisonOperator) &&
        (op == PreprocessingOpOrPunc::Spaceship ||
         (is_comparison(op) && op != PreprocessingOpOrPunc::EqualEqual &&
          op != PreprocessingOpOrPunc::ExclamationEqual));
    uint32_t spaceship = operator_name(PreprocessingOpOrPunc::Spaceship);
    if (r == AnalysisResult::WellFormed && three_way &&
        op != PreprocessingOpOrPunc::Spaceship)
        r = collect(spaceship, true, false);
    if (r != AnalysisResult::WellFormed)
        return r;
    if (three_way)
        VTRY_SET(r, collect(spaceship, true, true));
    /* [over.match.oper] (P2468R2, C++23's /4; clang applies it to C++20):
       a rewritten operator== candidate is one only where it is a rewrite
       target with its first operand */
    if (r == AnalysisResult::WellFormed && rewrites) {
        size_t kept = 0;
        for (size_t i = 0; i < candidates.size(); i++) {
            const OverloadCandidate &c = candidates[i];
            size_t first = 0;
            if (c.reversed)
                first = operands.size() - 1;
            if (c.rewritten && entity_table[c.function].name == equality &&
                !rewrite_target(c, operands[first].type))
                continue;
            candidates[kept++] = candidates[i];
        }
        candidates.resize(kept);
    }
    /* [over.ics.rank]/3.2.6, /3.3: an operator() chosen among the members
       whose every parameter is a reference binding its argument's own type
       (Pn &&... of a forwarding call: LLVM's callable_detail::Callable)
       is an exact match for each argument and binds the object without
       the user-defined conversion a surrogate's first parameter needs: no
       surrogate is as good.  Otherwise surrogates are not formed */
    if (r == AnalysisResult::WellFormed && surrogates) {
        OwnedArray<ExpressionMeaning> trial;
        for (const ExpressionMeaning &e : operands)
            trial.append(e);
        size_t chosen = 0;
        bool none = false;
        size_t unsupported_before = unsupported.size();
        AnalysisResult t = AnalysisResult::WellFormed;
        {
            DiagnosticsSuppressedIf hush(diagnostics, true);
            if (!candidates.empty())
                t = best_viable_function(n, candidates, none_value, trial,
                                         chosen, none);
        }
        unsupported.resize(unsupported_before);
        bool exact = t == AnalysisResult::WellFormed && !none &&
                     !candidates.empty() && candidates[chosen].member;
        if (exact) {
            CheckedSpan<const QualifiedType> ps =
                type_table.parameters(candidates[chosen].type.unqualified());
            if (ps.size() + 1 != operands.size())
                exact = false;
            for (size_t i = 0; exact && i < ps.size(); i++) {
                const struct Type &p = type_table[ps[i].unqualified()];
                if (p.kind != Type::Kind::LvalueReference &&
                    p.kind != Type::Kind::RvalueReference) {
                    exact = false;
                    break;
                }
                if (p.operand.unqualified() !=
                    operands[i + 1].type.unqualified())
                    exact = false;
            }
        }
        /* [over.call.object]/2: with no operator() and one conversion to a
           pointer to function, the surrogate call function is the only
           candidate: the caller converts the object and calls the result */
        bool several = false;
        if (!exact && candidates.empty() &&
            (viable_surrogate_target(operands[0], operands.size() - 1, several,
                                     operands)
                 .unqualified() ||
             !several))
            return AnalysisResult::WellFormed;
        if (!exact)
            return not_supported_because(
                n, "over.built",
                "a class conversion for a member-only or non-binary built-in "
                "operator");
    }
    /* [over.match.oper]/3: with no operator function viable for a binary
       operator that modifies no operand, the built-in candidates are left
       (doctest's int == Expression_lhs): as with no function at all.  (Not
       where C++20's rewritten candidates take part) */
    if (r == AnalysisResult::WellFormed && converts && !rewrites &&
        !three_way && operands.size() == 2 && !candidates.empty() &&
        (is_comparison(op) || op == PreprocessingOpOrPunc::Plus ||
         op == PreprocessingOpOrPunc::Minus)) {
        OwnedArray<ExpressionMeaning> trial;
        for (const ExpressionMeaning &e : operands)
            trial.append(e);
        size_t ignored = 0;
        bool none = false;
        size_t unsupported_before = unsupported.size();
        AnalysisResult t = AnalysisResult::WellFormed;
        {
            DiagnosticsSuppressedIf hush(diagnostics, true);
            t = best_viable_function(n, candidates, none_value, trial, ignored,
                                     none);
        }
        unsupported.resize(unsupported_before);
        if (t == AnalysisResult::WellFormed && none)
            candidates.clear();
    }
    /* set once builtin_via_conversion has reported an ambiguity */
    bool builtin_ambiguous = false;
    auto builtin_via_conversion = [&]() -> AnalysisResult {
        bool unary_builtin = false;
        if (converts && (unary_prefix || incdec)) {
            switch (op) {
            case PreprocessingOpOrPunc::PlusPlus:
            case PreprocessingOpOrPunc::MinusMinus:
            case PreprocessingOpOrPunc::Star:
            case PreprocessingOpOrPunc::Plus:
            case PreprocessingOpOrPunc::Minus:
            case PreprocessingOpOrPunc::Tilde:
                unary_builtin = true;
                break;
            default:
                break;
            }
        }
        /* a comma takes no conversion for its built-in operator
           ([expr.comma]) */
        bool no_conversion = op == PreprocessingOpOrPunc::Comma;
        if (converts && !logical && (!member_only || subscript) &&
            !no_conversion && (operands.size() == 2 || unary_builtin)) {
            /* [over.built]: no user-defined operator was found; convert class
               operands via their unique non-class conversion target and apply
               the built-in operator (a unary one: the caller does, with the
               converted operand in result) */
            bool left_of_modifying = false;
            auto convert_operand =
                [&](ExpressionMeaning &op_val,
                    Optional<const ExpressionMeaning &> other)
                -> AnalysisResult {
                const struct Type &ot = type_table[op_val.type.unqualified()];
                if (ot.kind != Type::Kind::ClassType)
                    return AnalysisResult::WellFormed;
                OwnedArray<EntityIndex> fns, templates;
                if (!visible_conversion_functions(ot.entity, fns, templates))
                    return not_supported_because(
                        n, "over.built",
                        "a built-in operator on a class whose conversion "
                        "functions are unknown");
                /* [over.built]'s operands are converted implicitly: no
                   explicit conversion function or template takes part
                   ([over.match.oper], [class.conv.fct]/2), and a class with
                   none else has no built-in candidate (view_interface's
                   explicit operator bool template) */
                bool implicit =
                    !templates.empty() &&
                    has_implicit_conversion_function_templates(ot.entity);
                for (EntityIndex f : fns)
                    implicit = implicit || !entity_table[f].explicit_;
                if (!implicit && (!fns.empty() || !templates.empty()))
                    return AnalysisResult::WellFormed;
                /* [temp.deduct.conv]: conversion function templates alone
                   convert to the pointer type of a comparison's other
                   operand, whose built-in candidate is then exact */
                /* (and the plain conversion functions of a class that has
                   several, operator void *() beside operator uintptr_t():
                   V8's StackSlot <= a const void *) */
                bool several_or_templates = fns.size() > 1;
                if (fns.empty() && !templates.empty())
                    several_or_templates = true;
                if (several_or_templates && other && is_comparison(op)) {
                    QualifiedType to =
                        compared_pointer_type(type_table, other->type);
                    bool converted = false;
                    if (to.unqualified()) {
                        VTRY(tr, conversion_function_call(n, op_val, to, false)
                                     .into(converted));
                    }
                    if (converted)
                        return AnalysisResult::WellFormed;
                }
                /* [class.conv.fct]/2: an explicit conversion function
                   converts only in direct-initialization, so explicit
                   templates take no part and the others decide alone
                   (raw_ptr's implicit operator T*() beside its explicit
                   operator U*() template) */
                /* [temp.deduct.conv]: an implicit template whose type does
                   not depend on its own parameters (llvm-libc's
                   BFloat16::operator float() with an enable_if parameter)
                   has the one specialization of that type: it converts
                   as a plain conversion function */
                bool open_templates = false;
                for (EntityIndex held : templates) {
                    OwnedArray<TemplateRef> group;
                    function_template_overloads(held, group);
                    for (TemplateRef g : group) {
                        if (conversion_template_explicit(g))
                            continue;
                        QualifiedType ret =
                            type_table
                                [entity_table[function_templates[g].entity]
                                     .type.unqualified()]
                                    .operand;
                        if (depends_on_template_parameter(ret)) {
                            /* [over.built]/12-14, [over.match.best]/2
                               (CWG425): operator T() yields every
                               promoted arithmetic type, each a built-in
                               candidate with the other arithmetic operand,
                               through a different specialization: none is
                               better ([over.ics.rank]/3.3) */
                            QualifiedType bare = ret;
                            const struct Type &rr =
                                type_table[bare.unqualified()];
                            if (rr.kind == Type::Kind::LvalueReference ||
                                rr.kind == Type::Kind::RvalueReference)
                                bare = rr.operand;
                            /* (its only template parameter T, and no
                               constraint: one more, defaulted, may restrict
                               T, cwg425's is_float<T>) */
                            const FunctionTemplate &ct = function_templates[g];
                            /* [temp.deduct.conv], [temp.constr]: a
                               constrained template that no arithmetic type
                               satisfies converts to none of the built-in
                               candidates' operands (OpenTTD's WindowNumber:
                               operator T() requires an enum or a class) */
                            if (!modifying &&
                                type_table[bare.unqualified()].kind ==
                                    Type::Kind::TemplateParameter &&
                                (head_constraint(ct.declaration) ||
                                 trailing_constraint(ct.declaration))) {
                                static constexpr std::array<FundamentalType, 10>
                                    arithmetic_types = {
                                        FundamentalType::Bool,
                                        FundamentalType::Int,
                                        FundamentalType::UnsignedInt,
                                        FundamentalType::LongInt,
                                        FundamentalType::UnsignedLongInt,
                                        FundamentalType::LongLongInt,
                                        FundamentalType::UnsignedLongLongInt,
                                        FundamentalType::Float,
                                        FundamentalType::Double,
                                        FundamentalType::LongDouble};
                                bool accepted = false;
                                for (FundamentalType candidate :
                                     arithmetic_types) {
                                    OwnedArray<EntityIndex> one_template;
                                    one_template.append(held);
                                    OwnedArray<EntityIndex> deduced;
                                    QualifiedType target = QualifiedType::make(
                                        type_table.fundamental(candidate),
                                        cv_none);
                                    if (!deduce_conversion_templates(
                                            one_template, target, deduced,
                                            true) ||
                                        !deduced.empty())
                                        accepted = true;
                                }
                                if (!accepted)
                                    continue;
                            }
                            if (other && !modifying && !subscript &&
                                ct.parameter_count == 1 &&
                                !head_constraint(ct.declaration) &&
                                !trailing_constraint(ct.declaration) &&
                                is_arithmetic(other->type) &&
                                type_table[bare.unqualified()].kind ==
                                    Type::Kind::TemplateParameter) {
                                builtin_ambiguous = true;
                                return ill_formed_at_token(
                                    at,
                                    "the built-in candidates through a "
                                    "conversion function template to any "
                                    "type are ambiguous",
                                    "over.match.best");
                            }
                            open_templates = true;
                            continue;
                        }
                        OwnedArray<EntityIndex> one;
                        one.append(held);
                        size_t before = fns.size();
                        if (!deduce_conversion_templates(one, ret, fns, true))
                            open_templates = true;
                        /* (a specialization found twice is one) */
                        for (size_t i = before; i < fns.size(); i++)
                            for (size_t j = 0; j < before; j++)
                                if (fns[j] == fns[i]) {
                                    fns[i] = fns[fns.size() - 1];
                                    fns.resize(fns.size() - 1);
                                    i--;
                                    break;
                                }
                    }
                }
                /* [over.built]/6: the candidates of the unary * are
                   operator*(T*) for the pointer types the operand's
                   conversion functions give; clang's candidate set takes
                   none from a template (nlohmann's basic_json under
                   libstdc++'s __cpp17_iterator concept: { *it }) */
                bool pointer_types_only =
                    op == PreprocessingOpOrPunc::Star && !other && !subscript;
                /* (templates that yield classes only give no pointer or
                   arithmetic type: pair's operator pair<Q1, Q2>()) */
                if (open_templates && !pointer_types_only &&
                    !conversion_templates_yield_classes(ot.entity))
                    return not_supported_because(
                        n, "over.built",
                        "a built-in operator on a class with conversion "
                        "function templates");
                /* [over.built]/14-15, /6, /13: the built-in subscript,
                   indirection and pointer arithmetic take pointers to
                   object types alone: a conversion to a pointer to void
                   is no candidate's (PR7851's operator void *() beside
                   operator unsigned *()) */
                if (subscript ||
                    (op == PreprocessingOpOrPunc::Star && !other) ||
                    ((op == PreprocessingOpOrPunc::Plus ||
                      op == PreprocessingOpOrPunc::Minus) &&
                     other)) {
                    OwnedArray<EntityIndex> kept;
                    for (EntityIndex f : fns) {
                        const struct Type &yields =
                            type_table[conversion_function_result(f)
                                           .type.unqualified()];
                        bool to_void = false;
                        if (yields.kind == Type::Kind::Pointer) {
                            const struct Type &pointee =
                                type_table[yields.operand.unqualified()];
                            to_void =
                                pointee.kind == Type::Kind::Fundamental &&
                                pointee.fundamental == FundamentalType::Void;
                        }
                        if (!to_void)
                            kept.append(f);
                    }
                    if (!kept.empty())
                        fns = static_cast<OwnedArray<EntityIndex> &&>(kept);
                }
                /* pointer conversion functions that differ in the cv of
                   the object and of the pointee (operator T *() and
                   operator const T *() const) are one choice */
                EntityIndex preferred =
                    preferred_pointer_conversion(fns, op_val.type.cv());
                QualifiedType target;
                /* [over.built]/16-17, [over.match.oper]/3.3: a comparison
                   with a scoped enumeration, which converts to no other
                   type and nothing but itself to it ([conv.prom],
                   [conv.integral]), has the one viable built-in candidate
                   of that type: the class's other conversion functions
                   take no part (V8's RegisterRepresentation, its own Enum
                   and its base's) */
                QualifiedType scoped;
                if (other && is_comparison(op))
                    scoped = scoped_enumeration_among(fns, other->type);
                /* [over.match.best]/2.2: with several conversion functions
                   (operator void *() and operator uintptr_t()) and another
                   operand of an arithmetic type that one of them yields
                   exactly, the built-in candidate through it needs no
                   conversion of that operand, and the pointer ones need an
                   integral conversion: it is the better one (V8's
                   StackSlot - uintptr_t) */
                if (other && !scoped.unqualified() && fns.size() > 1 &&
                    type_table[other->type.unqualified()].kind ==
                        Type::Kind::Fundamental) {
                    size_t exact = 0;
                    QualifiedType arithmetic_type;
                    bool arithmetic_differ = false;
                    QualifiedType wanted =
                        QualifiedType::make(other->type.unqualified(), cv_none);
                    for (EntityIndex f : fns) {
                        if (entity_table[f].explicit_)
                            continue;
                        QualifiedType rt = conversion_function_result(f).type;
                        QualifiedType plain =
                            QualifiedType::make(rt.unqualified(), cv_none);
                        if (type_table[rt.unqualified()].kind ==
                            Type::Kind::Fundamental) {
                            if (!arithmetic_type.unqualified())
                                arithmetic_type = plain;
                            else if (arithmetic_type != plain)
                                arithmetic_differ = true;
                        }
                        if (QualifiedType::make(rt.unqualified(), cv_none) ==
                            wanted)
                            exact++;
                    }
                    /* [over.match.best]/2: the class operand's user-defined
                       conversion sequences through different conversion
                       functions are indistinguishable
                       ([over.ics.rank]/3.3), and every arithmetic
                       operand type has a built-in candidate
                       ([over.built]/12-14): the other operand's exact
                       match then decides nothing between them (S + 1 with
                       operator int and operator double) */
                    if (arithmetic_differ) {
                        builtin_ambiguous = true;
                        return ill_formed_at_token(
                            at,
                            "the built-in candidates through different "
                            "conversion functions are ambiguous",
                            "over.match.best");
                    }
                    if (exact == 1)
                        scoped = wanted;
                }
                /* [over.built]/14-15, [over.match.best]/2: one conversion
                   function to an arithmetic type and one to an object
                   pointer, the other operand arithmetic (PR8477's
                   operator bool() and operator const char *() + a long
                   long).  The class operand's conversions through the two
                   functions are indistinguishable ([over.ics.rank]/3.3),
                   so the other operand decides: to the arithmetic
                   candidate's promoted type it converts exactly or by a
                   promotion, to the pointer candidate's std::ptrdiff_t
                   exactly only when it has that type, which leaves the
                   two ambiguous.  A floating operand, or an integer minus
                   the class, has no pointer candidate; a subscript has no
                   arithmetic one */
                /* (both operands of the class: the arithmetic candidate
                   and a pointer one take different conversion functions
                   for one operand at least; the pointer difference takes
                   them for both, which leaves it and the arithmetic one
                   ambiguous, and pointer + integer converts the integer
                   operand, by the arithmetic function, worse than the
                   arithmetic candidate's promotion unless that yields
                   std::ptrdiff_t: PR8477's foo - foo) */
                bool same_class =
                    other && !subscript &&
                    other->type.unqualified() == op_val.type.unqualified();
                if (other && !scoped.unqualified() && fns.size() == 2 &&
                    (is_arithmetic(other->type) || same_class) &&
                    (subscript || op == PreprocessingOpOrPunc::Plus ||
                     op == PreprocessingOpOrPunc::Minus)) {
                    EntityIndex arithmetic, pointer;
                    for (EntityIndex f : fns) {
                        if (entity_table[f].explicit_)
                            continue;
                        ExpressionMeaning result =
                            conversion_function_result(f);
                        if (type_table[result.type.unqualified()].kind ==
                                Type::Kind::Fundamental &&
                            is_arithmetic(result.type))
                            arithmetic = f;
                        else if (is_object_pointer(result.type) &&
                                 require_complete(
                                     type_table[result.type.unqualified()]
                                         .operand))
                            pointer = f;
                    }
                    bool left = &other.value() != &operands[0];
                    if (arithmetic && pointer && same_class) {
                        QualifiedType a =
                            conversion_function_result(arithmetic).type;
                        if (op == PreprocessingOpOrPunc::Minus ||
                            a.unqualified() ==
                                type_table.fundamental(
                                    ptrdiff_fundamental_type())) {
                            builtin_ambiguous = true;
                            return ill_formed_at_token(
                                at,
                                "the built-in candidates through an "
                                "arithmetic and a pointer conversion "
                                "function are ambiguous",
                                "over.match.best");
                        }
                        VTRY_VALUE(converted, conversion_function_call(
                                                  n, op_val,
                                                  QualifiedType::make(
                                                      a.unqualified(), cv_none),
                                                  false));
                        if (converted)
                            return AnalysisResult::WellFormed;
                    } else if (arithmetic && pointer) {
                        bool integral_other =
                            is_integral(other->type) &&
                            type_table[other->type.unqualified()].kind ==
                                Type::Kind::Fundamental;
                        bool pointer_viable =
                            integral_other &&
                            (left || op != PreprocessingOpOrPunc::Minus);
                        bool arithmetic_viable = !subscript;
                        QualifiedType difference = QualifiedType::make(
                            type_table.fundamental(ptrdiff_fundamental_type()),
                            cv_none);
                        EntityIndex chosen;
                        if (pointer_viable && arithmetic_viable &&
                            other->type.unqualified() ==
                                difference.unqualified()) {
                            builtin_ambiguous = true;
                            return ill_formed_at_token(
                                at,
                                "the built-in candidates through an "
                                "arithmetic and a pointer conversion "
                                "function are ambiguous",
                                "over.match.best");
                        }
                        if (arithmetic_viable)
                            chosen = arithmetic;
                        else if (pointer_viable)
                            chosen = pointer;
                        if (chosen) {
                            QualifiedType to =
                                conversion_function_result(chosen).type;
                            VTRY_VALUE(converted,
                                       conversion_function_call(
                                           n, op_val,
                                           QualifiedType::make(to.unqualified(),
                                                               cv_none),
                                           false));
                            if (converted)
                                return AnalysisResult::WellFormed;
                        }
                    }
                }
                /* [over.built]/9: unary + has a candidate T *operator+(T *)
                   for every pointer type.  With conversion functions to
                   several pointer types, each one's own candidate takes
                   the function [over.match.conv] selects for it; two that
                   take different ones are indistinguishable
                   ([over.ics.rank]/3.3), and so is every other candidate
                   from one of them: none is best ([over.match.best]/2) */
                if (!other && op == PreprocessingOpOrPunc::Plus &&
                    fns.size() > 1) {
                    EntityIndex first_chosen;
                    bool pointers = true, decided = true, differ = false;
                    for (EntityIndex f : fns) {
                        if (entity_table[f].explicit_)
                            continue;
                        QualifiedType rt = conversion_function_result(f).type;
                        if (type_table[rt.unqualified()].kind !=
                            Type::Kind::Pointer) {
                            pointers = false;
                            break;
                        }
                        bool ambiguous = false, unknown = false;
                        EntityIndex chosen = conversion_function_for(
                            op_val,
                            QualifiedType::make(rt.unqualified(), cv_none),
                            false, ambiguous, unknown);
                        if (!chosen) {
                            decided = false;
                            break;
                        }
                        if (!first_chosen)
                            first_chosen = chosen;
                        else if (chosen != first_chosen)
                            differ = true;
                    }
                    if (pointers && decided && differ) {
                        builtin_ambiguous = true;
                        return ill_formed_at_token(
                            at,
                            "the built-in candidates through different "
                            "conversion functions are ambiguous",
                            "over.match.best");
                    }
                }
                for (EntityIndex f : fns) {
                    if (entity_table[f].explicit_ ||
                        (preferred && f != preferred))
                        continue;
                    ExpressionMeaning result = conversion_function_result(f);
                    QualifiedType rt = result.type;
                    if (left_of_modifying &&
                        result.category != ValueCategory::Lvalue)
                        /* a modified operand binds to a function that
                           returns an lvalue reference alone */
                        continue;
                    const struct Type &rtr = type_table[rt.unqualified()];
                    if (rtr.kind == Type::Kind::ClassType)
                        continue;
                    QualifiedType unq =
                        QualifiedType::make(rt.unqualified(), cv_none);
                    if (scoped.unqualified() && unq != scoped)
                        continue;
                    if (!target.unqualified())
                        target = unq;
                    else if (target != unq)
                        return not_supported_because(
                            n, "over.built",
                            "a built-in operator on a class converting to "
                            "several types");
                }
                /* [over.built]/6: no conversion function gives a pointer
                   (a template gives none, above): operator*(T*) has no
                   candidate; the caller's built-in * finds the class
                   operand no pointer */
                if (!target.unqualified() &&
                    ((op == PreprocessingOpOrPunc::Star && !other &&
                      !subscript && fns.empty()) ||
                     conversion_functions_yield_classes(ot.entity)))
                    return AnalysisResult::WellFormed;
                if (!target.unqualified())
                    return not_supported_because(
                        n, "over.built",
                        "a built-in operator on a class with no non-class "
                        "conversion target");
                VTRY_VALUE(converted,
                           conversion_function_call(n, op_val, target, false));
                if (!converted)
                    return not_supported_because(
                        n, "over.built",
                        "a built-in operator whose class operand conversion "
                        "could not be formed");
                return AnalysisResult::WellFormed;
            };
            ExpressionMeaning lhs = operands[0];
            left_of_modifying = modifying;
            if (unary_builtin) {
                VTRY(ur, convert_operand(lhs, none_value));
                m = lhs;
                return AnalysisResult::WellFormed;
            }
            ExpressionMeaning rhs = operands[1];
            VTRY(lr, convert_operand(lhs, operands[1]));
            left_of_modifying = false;
            VTRY(rr, convert_operand(rhs, operands[0]));
            if (subscript || modifying) {
                /* [over.sub], [over.built]/18-19: no operator function: the
                   built-in subscript or compound assignment (the caller's)
                   takes the converted operands */
                operands[0] = lhs;
                operands[1] = rhs;
                return AnalysisResult::WellFormed;
            }
            /* [over.built]/16: a comparison's candidates are of a type
               an operand has or a conversion function yields:
               [impl.clang] with pointers to members of two types, the one
               the other converts to (a composite pointer type of neither
               is no candidate's) */
            if (is_member_pointer(lhs.type) && is_member_pointer(rhs.type) &&
                lhs.type.unqualified() != rhs.type.unqualified()) {
                ConversionSequence to_left =
                    implicit_conversion_sequence(rhs, lhs.type, false);
                ConversionSequence to_right =
                    implicit_conversion_sequence(lhs, rhs.type, false);
                if (to_left.kind == ConversionSequence::Form::Unknown ||
                    to_right.kind == ConversionSequence::Form::Unknown)
                    return not_supported_because(
                        n, "over.built",
                        "a built-in comparison of pointers to members whose "
                        "conversions are not known");
                if (to_left.kind != ConversionSequence::Form::Standard &&
                    to_right.kind != ConversionSequence::Form::Standard)
                    return ill_formed(n,
                                      "no built-in comparison candidate takes "
                                      "both pointers to members",
                                      "over.built");
            }
            VTRY(br, builtin_binary(n, at, op, lhs, rhs, m));
            handled = true;
            return AnalysisResult::WellFormed;
        }
        return AnalysisResult::IllFormed;
    };
    if (op == PreprocessingOpOrPunc::Equal) {
        /* [over.match.viable]/3: a function whose constraints are not
           satisfied is none; what is left of the assignment operators
           decides whether the class's own is one without an entity */
        size_t kept = 0;
        for (size_t i = 0; i < candidates.size(); i++)
            if (!candidates[i].function ||
                !entity_table[candidates[i].function].constraint_unsatisfied)
                candidates[kept++] = candidates[i];
        candidates.resize(kept);
    }
    if (candidates.empty()) {
        AnalysisResult br = builtin_via_conversion();
        if (builtin_ambiguous)
            return br;
        if (br != AnalysisResult::IllFormed)
            return br;
        return AnalysisResult::WellFormed;
    }
    if (converts && candidates.empty())
        return not_supported_because(
            n, "over.built",
            "a built-in operator through a conversion with no candidates");
    bool deleted_copy = false;
    if (op == PreprocessingOpOrPunc::Equal) {
        /* [class.copy.assign]/2: "If the class definition does not
           explicitly declare a copy assignment operator, one is declared
           implicitly": a candidate too, which analysis does not form */
        EntityIndex c = type_table[operands[0].type.unqualified()].entity;
        bool copy = false;
        /* (a template specialization is none, [class.copy.assign]/1; where
           the implicit one is not deleted, one taking c is taken to be the
           better candidate and no implicit one is weighed against it) */
        for (const OverloadCandidate &k : candidates) {
            if (copy_assignment_operator(k.function, c))
                copy = true;
            const struct Type &ft = type_table[k.type.unqualified()];
            if (k.template_index && ft.kind == Type::Kind::Function &&
                ft.parameter_count == 1 &&
                stripped(type_table.parameters(k.type.unqualified())[0]) ==
                    entity_table[c].type.unqualified() &&
                !copy_assignment_deleted(c)) {
                /* a specialization taking X by value or const X& loses to
                   the implicit non-template ([over.match.best]/2.4) */
                QualifiedType p =
                    type_table.parameters(k.type.unqualified())[0];
                const struct Type &ref = type_table[p.unqualified()];
                /* [class.copy.assign]/4: where an implicit move
                   assignment operator is declared, its C&& ties with a
                   specialization's for an rvalue of the class and, no
                   template, wins ([over.match.best]/2.4) */
                const Entity &x = entity_table[c];
                bool implicit_move =
                    !x.defaulted_copy_assignment &&
                    !x.defaulted_copy_constructor &&
                    !declares_copy_constructor(c) &&
                    !(x.details().destructor &&
                      !entity_table[x.details().destructor].implicit);
                bool rvalue_operand =
                    operands.size() == 2 &&
                    operands[1].category != ValueCategory::Lvalue &&
                    operands[1].type.unqualified() ==
                        operands[0].type.unqualified();
                if ((ref.kind == Type::Kind::RvalueReference &&
                     !(implicit_move && rvalue_operand &&
                       assigned_bitwise(c))) ||
                    (ref.kind == Type::Kind::LvalueReference &&
                     !ref.operand.cv().has(cv_const)) ||
                    !assigned_bitwise(c))
                    copy = true;
            }
        }
        /* [class.copy.assign]/3, /9: X& operator=(X&&) = default beside a
           user-declared copy assignment operator, of a class assigned
           bitwise: trivial, no entity (implicit_assignments), and the
           better candidate for an rvalue of the class ([over.ics.rank]
           /3.2.3): the built-in copy */
        if (copy && operands.size() == 2 &&
            operands[1].category != ValueCategory::Lvalue &&
            operands[1].type.unqualified() == operands[0].type.unqualified() &&
            !operands[1].type.cv().any(cv_const | cv_volatile) &&
            !restricted_trivial_assignment(c) && moved_bitwise(c))
            return AnalysisResult::WellFormed;
        if (!copy) {
            /* [class.copy.assign]/2: a class that declares a move assignment
               operator and no copy assignment operator has its implicit copy
               assignment operator defined as deleted; it is a candidate
               ([over.match.funcs]) taking const X&, which is settled below
               for a right operand of the class's own type */
            bool declares_move = false, const_move = false;
            for (const OverloadCandidate &k : candidates)
                if (!k.rewritten && !k.reversed &&
                    !entity_table[k.function].implicit &&
                    move_assignment_operator(k.function, c)) {
                    declares_move = true;
                    QualifiedType p = type_table.parameters(
                        entity_table[k.function].type.unqualified())[0];
                    if (type_table[p.unqualified()].operand.cv().has(cv_const))
                        const_move = true;
                }
            /* [ext.clang] before C++11 a move assignment operator (&& an
               extension) deletes no implicit copy one: an lvalue of the
               class binds only the implicit const X& (the built-in copy
               below), an rvalue binds X&& better ([over.ics.rank]/3.2.3) */
            bool cxx03_move_wins = false;
            if (declares_move && operands.size() == 2 &&
                !tokens.files.behavior.has(LanguageFeature::RvalueReferences) &&
                !copy_assignment_deleted(c) &&
                operands[1].type.unqualified() ==
                    operands[0].type.unqualified() &&
                !operands[1].type.cv().has(cv_volatile)) {
                if (operands[1].category == ValueCategory::Lvalue ||
                    (operands[1].type.cv().has(cv_const) && !const_move))
                    return AnalysisResult::WellFormed;
                cxx03_move_wins = true;
            }
            /* a copy assignment operator declared defaulted has no
               candidate here, and is no implicit one */
            /* [class.copy.assign]/2, /4: the implicit operators are
               non-const, non-volatile members, no candidates for a cv
               left operand ([over.match.funcs]/4): std::ignore = x */
            bool implicit_viable =
                !operands[0].type.cv().any(cv_const | cv_volatile) &&
                !cxx03_move_wins;
            /* their parameters, const X& and X&&, bind no volatile X
               ([dcl.init.ref]/5) */
            if (operands.size() == 2 &&
                operands[1].type.unqualified() ==
                    operands[0].type.unqualified() &&
                operands[1].type.cv().has(cv_volatile))
                implicit_viable = false;
            /* [over.ics.rank]/3.1: "List-initialization sequence L1 is a
               better conversion sequence than list-initialization sequence
               L2 if L1 converts to std::initializer_list<X> for some X and
               L2 does not": for a braced right operand, a viable operator=
               taking an initializer_list (hwy::Span's) beats the implicit
               ones, whose const C& and C&& are no initializer_list */
            if (implicit_viable && syntax.size() == 2 &&
                syntax[1].is(SyntaxKind::BracedInitList)) {
                OwnedArray<OverloadCandidate> listed;
                for (const OverloadCandidate &k : candidates) {
                    const struct Type &made = type_table[k.type.unqualified()];
                    if (k.rewritten || k.reversed ||
                        made.kind != Type::Kind::Function ||
                        made.parameter_count != 1)
                        continue;
                    QualifiedType p =
                        type_table.parameters(k.type.unqualified())[0];
                    if (list_initializer_list(p))
                        listed.append(k);
                }
                if (!listed.empty()) {
                    OwnedArray<ExpressionMeaning> trial;
                    for (const ExpressionMeaning &e : operands)
                        trial.append(e);
                    size_t ignored = 0;
                    bool none = false;
                    size_t unsupported_before = unsupported.size();
                    AnalysisResult t = AnalysisResult::WellFormed;
                    {
                        DiagnosticsSuppressedIf hush(diagnostics, true);
                        t = best_viable_function(n, listed, none_value, trial,
                                                 ignored, none, true, syntax);
                    }
                    unsupported.resize(unsupported_before);
                    if (t == AnalysisResult::WellFormed && !none)
                        implicit_viable = false;
                }
            }
            const struct Type &right_record =
                type_table[operands[1 % operands.size()].type.unqualified()];
            bool ambiguous_base = false;
            /* (a right operand of another class, none derived from c: its
               conversion to const X& decides as for one of no class) */
            bool other_class =
                operands.size() == 2 &&
                right_record.kind == Type::Kind::ClassType &&
                right_record.entity != c &&
                entity_table[right_record.entity].kind ==
                    Entity::Kind::ClassType &&
                entity_table[right_record.entity].details().size &&
                !base_step(right_record.entity, c, ambiguous_base) &&
                !ambiguous_base;
            /* (an enumeration has an entity, and converts to a class by
               a user-defined conversion only, as other non-class types) */
            bool enumeration_right =
                right_record.kind == Type::Kind::Enumeration;
            /* (a right operand of a class derived from c: the implicit
               copy assignment binds const X& to it by a derived-to-base
               conversion, [over.ics.ref]/1, a Conversion rank) */
            bool ambiguous_derived = false;
            bool derived_right =
                operands.size() == 2 &&
                right_record.kind == Type::Kind::ClassType &&
                right_record.entity != c &&
                entity_table[right_record.entity].kind ==
                    Entity::Kind::ClassType &&
                entity_table[right_record.entity].details().size &&
                base_step(right_record.entity, c, ambiguous_derived) &&
                !ambiguous_derived;
            if (implicit_viable && syntax.size() == 2 &&
                syntax[1].is(SyntaxKind::BracedInitList)) {
                /* [over.match.viable]/4, [over.ics.list]: the implicit or
                   defaulted X& operator=(const X&) (and X&&) is no candidate
                   when the braced right operand cannot copy-list-initialize X */
                SubstitutionMark mark = mark_substitution();
                QualifiedType list_target = QualifiedType::make(
                    entity_table[c].type.unqualified(), cv_none);
                InitializedValue value;
                substituting++;
                AnalysisResult lr =
                    list_initialization(syntax[1], list_target, false, value);
                substituting--;
                undo_substitution(mark);
                if (lr == AnalysisResult::IllFormed)
                    implicit_viable = false;
            } else if (implicit_viable && operands.size() == 2 &&
                       (type_table[operands[1].type.unqualified()].entity ==
                            0 ||
                        enumeration_right || other_class)) {
                /* [over.match.viable]/4: the implicit or defaulted
                   X& operator=(const X&) (and X&&) is no candidate when the
                   right operand, of no class type or an unrelated class, has
                   no implicit conversion sequence to the parameter
                   ([over.best.ics]): one operator= taking another type is the
                   only candidate */
                QualifiedType parameter = QualifiedType::make(
                    type_table.lvalue_reference_to(QualifiedType::make(
                        entity_table[c].type.unqualified(), cv_const)),
                    cv_none);
                ConversionSequence s =
                    implicit_conversion_sequence(operands[1], parameter, true);
                if (s.kind == ConversionSequence::Form::Bad)
                    implicit_viable = false;
            }
            /* [over.match.viable]/4: nor where it takes X& and the right
               operand, of type X, is const or an rvalue */
            if (implicit_viable && operands.size() == 2 &&
                operands[1].type.unqualified() ==
                    operands[0].type.unqualified() &&
                !assignment_source_binds(c, operands[1]))
                implicit_viable = false;
            /* [class.copy.assign]/2, /9: the implicit copy assignment of
               a class assigned bitwise, its right operand of the class's
               own type, where no declared operator= is viable (libc++'s
               ostreambuf_iterator, whose operator=(_CharT) takes no
               iterator): the built-in copy (class_assignment) */
            if (implicit_viable && !declares_move &&
                !copy_assignment_deleted(c) && operands.size() == 2 &&
                operands[1].type.unqualified() ==
                    operands[0].type.unqualified() &&
                !operands[0].type.cv().has(cv_const) && assigned_bitwise(c)) {
                /* [class.copy.assign]/2, [over.ics.rank]/3.2: the implicit
                   copy assignment operator C& operator=(const C&) has an
                   identity conversion for a right operand of type C; any
                   declared operator= whose parameter's unqualified
                   non-reference type is not C requires a derived-to-base or
                   user-defined conversion and is strictly worse */
                bool same_type_candidate = false;
                /* (a specialization taking C by value or const C& converts
                   no better and loses to a non-template,
                   [over.match.best]/2.4) */
                OwnedArray<OverloadCandidate> others;
                for (const OverloadCandidate &k : candidates) {
                    const struct Type &made = type_table[k.type.unqualified()];
                    if (k.template_index && made.kind == Type::Kind::Function &&
                        made.parameter_count == 1) {
                        QualifiedType p =
                            type_table.parameters(k.type.unqualified())[0];
                        const struct Type &ref = type_table[p.unqualified()];
                        if (p.unqualified() == operands[0].type.unqualified() ||
                            (ref.kind == Type::Kind::LvalueReference &&
                             ref.operand.unqualified() ==
                                 operands[0].type.unqualified() &&
                             ref.operand.cv() == cv_const))
                            continue;
                        /* (an rvalue: the implicit C&& is as good as a
                           forwarding reference's C&&, and no template) */
                        if (ref.kind == Type::Kind::RvalueReference &&
                            ref.operand.unqualified() ==
                                operands[0].type.unqualified() &&
                            ref.operand.cv() == cv_none &&
                            operands[1].category != ValueCategory::Lvalue)
                            continue;
                    }
                    others.append(k);
                    const Entity &ke = entity_table[k.function];
                    const struct Type &ft = type_table[ke.type.unqualified()];
                    if (ft.kind != Type::Kind::Function ||
                        ft.parameter_count != 1) {
                        same_type_candidate = true;
                        break;
                    }
                    CheckedSpan<const QualifiedType> params =
                        type_table.parameters(ke.type.unqualified());
                    if (stripped(params[0]) == operands[0].type.unqualified()) {
                        same_type_candidate = true;
                        break;
                    }
                }
                if (!same_type_candidate)
                    return AnalysisResult::WellFormed;
                /* [over.ics.rank]/3.2.6: a non-template operator=(C&) binds
                   a non-const lvalue C by a less cv-qualified reference
                   than the implicit operator=(const C&): it beats the
                   implicit one, which is then no best viable function */
                bool beaten = false;
                if (operands[1].category == ValueCategory::Lvalue &&
                    operands[1].type.cv() == cv_none)
                    for (const OverloadCandidate &k : others) {
                        if (k.template_index || !k.function)
                            continue;
                        const struct Type &kt =
                            type_table[entity_table[k.function]
                                           .type.unqualified()];
                        if (kt.kind != Type::Kind::Function ||
                            kt.parameter_count != 1 || kt.variadic)
                            continue;
                        QualifiedType p = type_table.parameters(
                            entity_table[k.function].type.unqualified())[0];
                        const struct Type &ref = type_table[p.unqualified()];
                        if (ref.kind == Type::Kind::LvalueReference &&
                            ref.operand.unqualified() ==
                                operands[0].type.unqualified() &&
                            ref.operand.cv() == cv_none)
                            beaten = true;
                    }
                OwnedArray<ExpressionMeaning> trial;
                for (const ExpressionMeaning &e : operands)
                    trial.append(e);
                size_t ignored = 0;
                bool none = false;
                size_t unsupported_before = unsupported.size();
                AnalysisResult t = AnalysisResult::WellFormed;
                {
                    DiagnosticsSuppressedIf hush(diagnostics, true);
                    if (others.empty())
                        none = true;
                    else
                        t = best_viable_function(n, others, none_value, trial,
                                                 ignored, none);
                }
                unsupported.resize(unsupported_before);
                if (t == AnalysisResult::WellFormed && none)
                    return AnalysisResult::WellFormed;
                if (beaten)
                    implicit_viable = false;
            }
            bool derived_right_wins = true;
            if (implicit_viable && operands.size() == 2 &&
                (type_table[operands[1].type.unqualified()].entity == 0 ||
                 enumeration_right || other_class || derived_right)) {
                /* [over.ics.rank]/2: the implicit C& operator=(const C&) (and
                   C&&) requires a user-defined conversion for a right operand
                   of an unrelated type; a non-const member operator= with a
                   standard conversion sequence for the right operand is
                   strictly better and the implicit operator cannot win */
                for (const OverloadCandidate &k : candidates) {
                    if (!k.function)
                        continue;
                    const Entity &ke = entity_table[k.function];
                    const struct Type &ft = type_table[ke.type.unqualified()];
                    if (ft.kind != Type::Kind::Function ||
                        ft.parameter_count != 1 || ke.member_cv.has(cv_const))
                        continue;
                    CheckedSpan<const QualifiedType> params =
                        type_table.parameters(ke.type.unqualified());
                    ConversionSequence cs = implicit_conversion_sequence(
                        operands[1], params[0], true);
                    /* (an exact match beats a derived-to-base conversion,
                       [over.ics.rank]/4.4: a derived right operand needs
                       the better rank) */
                    if (cs.kind == ConversionSequence::Form::Standard &&
                        (!derived_right || cs.rank == 0)) {
                        implicit_viable = false;
                        break;
                    }
                    /* [over.ics.rank]/4.4.1: the conversion of a derived
                       class to its base c is better than the one to a base
                       of c (a declared operator=(Base) of c's base): the
                       implicit one wins that */
                    if (derived_right &&
                        cs.kind == ConversionSequence::Form::Standard) {
                        EntityIndex parameter_class =
                            type_table[referenced_type(params[0]).unqualified()]
                                .entity;
                        bool ambiguous_up = false;
                        if (!parameter_class ||
                            !base_step(c, parameter_class, ambiguous_up) ||
                            ambiguous_up)
                            derived_right_wins = false;
                    }
                }
            } else {
                derived_right_wins = false;
            }
            if (implicit_viable && derived_right && derived_right_wins &&
                !declares_move && !copy_assignment_deleted(c) &&
                operands.size() == 2 && !operands[0].type.cv().has(cv_const) &&
                assigned_bitwise(c))
                return AnalysisResult::WellFormed;
            /* [over.match.viable]/2: where no declared operator= is viable
               (e.g. std::optional<E> = e, whose operator=(U&&) is constrained
               away, or Local<T> = LocalUnchecked<T>), the implicit ones
               are the only candidates: class_assignment converts */
            if (implicit_viable && !declares_move &&
                !copy_assignment_deleted(c) && operands.size() == 2 &&
                !operands[0].type.cv().has(cv_const) && assigned_bitwise(c)) {
                OwnedArray<ExpressionMeaning> trial;
                for (const ExpressionMeaning &e : operands)
                    trial.append(e);
                size_t ignored = 0;
                bool none = false;
                size_t unsupported_before = unsupported.size();
                AnalysisResult t = AnalysisResult::WellFormed;
                {
                    DiagnosticsSuppressedIf hush(diagnostics, true);
                    t = best_viable_function(n, candidates, none_value, trial,
                                             ignored, none, true, syntax);
                }
                unsupported.resize(unsupported_before);
                if (t == AnalysisResult::WellFormed && none)
                    return AnalysisResult::WellFormed;
            }
            /* [over.ics.list]/7, [over.match.best]/2: `optional = {}`: an
               empty braced right operand value-initializes a temporary X
               for the implicit move assignment, whose X&& conversion is as
               good as a template operator=(U&&)'s and a non-template wins */
            if (implicit_viable && !declares_move &&
                !copy_assignment_deleted(c) && operands.size() == 2 &&
                syntax.size() == 2 &&
                syntax[1].is(SyntaxKind::BracedInitList) &&
                !operands[0].type.cv().has(cv_const) && assigned_bitwise(c)) {
                OwnedArray<SyntaxElement> list_items;
                OwnedArray<uint32_t> list_packs;
                if (list_clauses(syntax[1], list_items, list_packs) ==
                        AnalysisResult::WellFormed &&
                    list_items.empty())
                    return AnalysisResult::WellFormed;
            }
            /* [class.copy.assign]/2, /9, [over.ics.rank]/3.2.3: a copy
               assignment operator declared defaulted is no entity; where
               it is trivial, a class's own lvalue or const right operand,
               which a declared move assignment operator's X&& does not
               bind, is copied by it: the built-in copy (class_assignment) */
            bool only_moves = true;
            for (const OverloadCandidate &k : candidates)
                if (k.rewritten || k.reversed || k.template_index ||
                    !move_assignment_operator(k.function, c))
                    only_moves = false;
            if (implicit_viable && declares_move && only_moves &&
                entity_table[c].defaulted_copy_assignment &&
                operands.size() == 2 &&
                operands[1].type.unqualified() ==
                    operands[0].type.unqualified() &&
                (operands[1].category == ValueCategory::Lvalue ||
                 operands[1].type.cv().has(cv_const)) &&
                copied_bitwise(c))
                return AnalysisResult::WellFormed;
            /* (a non-const rvalue of the class is bound better by the
               declared move assignment operator's X&&, [over.ics.rank]
               /3.2.3, than by the defaulted copy's const X&: that one is
               no competitor) */
            if (implicit_viable && declares_move &&
                entity_table[c].defaulted_copy_assignment &&
                operands.size() == 2 &&
                operands[1].type.unqualified() ==
                    operands[0].type.unqualified() &&
                operands[1].category != ValueCategory::Lvalue &&
                !operands[1].type.cv().has(cv_const))
                implicit_viable = false;
            /* (a right operand of no class type converts to X by a
               constructor, [over.best.ics]/6, the same one for the declared
               X&& and the implicit const X&: the temporary it makes is an
               rvalue, which X&& binds better, [over.ics.rank]/3.3, /3.2.3;
               the implicit one, deleted by the declared move, /2, is no
               competitor) */
            if (implicit_viable && declares_move && operands.size() == 2 &&
                (!type_table[operands[1].type.unqualified()].entity ||
                 enumeration_right))
                implicit_viable = false;
            /* (the same for a braced right operand that list-initializes X,
               `optional = {}`: it makes a temporary X, an rvalue) */
            if (implicit_viable && declares_move &&
                entity_table[c].defaulted_copy_assignment &&
                operands.size() == 2 && syntax.size() == 2 &&
                syntax[1].is(SyntaxKind::BracedInitList))
                implicit_viable = false;
            /* [namespace.udecl]/15: a base's operator= a using-declaration
               names, whose parameter is the implicit copy assignment's
               const X&, is hidden by it; with every candidate such, the
               trivial implicit one is called: the built-in copy */
            bool all_hidden = !candidates.empty();
            for (const OverloadCandidate &k : candidates) {
                if (!all_hidden)
                    break;
                const Entity &f = entity_table[k.function];
                const struct Type &ft = type_table[f.type.unqualified()];
                if (k.rewritten || k.reversed || k.template_index ||
                    f.enclosing == c || ft.parameter_count != 1) {
                    all_hidden = false;
                    continue;
                }
                QualifiedType p =
                    type_table.parameters(f.type.unqualified())[0];
                const struct Type &pt = type_table[p.unqualified()];
                all_hidden = pt.kind == Type::Kind::LvalueReference &&
                             pt.operand.cv() == cv_const &&
                             type_table[pt.operand.unqualified()].kind ==
                                 Type::Kind::ClassType &&
                             type_table[pt.operand.unqualified()].entity == c;
            }
            if (implicit_viable && all_hidden && !declares_move &&
                !copy_assignment_deleted(c) && operands.size() == 2 &&
                !operands[0].type.cv().has(cv_const) &&
                operands[1].type.unqualified() ==
                    operands[0].type.unqualified() &&
                assigned_bitwise(c))
                return AnalysisResult::WellFormed;
            if (implicit_viable) {
                /* (/7: one deleted for a const or reference member is a
                   candidate as the one a declared move deletes) */
                if ((!declares_move && !copy_assignment_deleted(c)) ||
                    entity_table[c].defaulted_copy_assignment ||
                    operands.size() != 2 ||
                    operands[1].type.unqualified() !=
                        operands[0].type.unqualified())
                    return not_supported_because(
                        n, "class.copy.assign",
                        "an assignment where the implicit copy assignment may "
                        "also be viable");
                deleted_copy = true;
            }
        }
    }
    /* [over.match.oper]/3.3, [over.built]/16: operands of one enumeration
       type have a built-in ==, !=, <, ... candidate whose parameters bind
       them exactly; an operator function that converts an operand by a
       user-defined conversion (a friend of the enumeration's class taking
       that class, whose converting constructor takes the enumeration:
       libc++'s text_encoding) is worse in that argument and better in none,
       so it is no candidate that matters ([over.match.best]/2) */
    if (!any_class && operands.size() == 2 && is_comparison(op) &&
        type_table[operands[0].type.unqualified()].kind ==
            Type::Kind::Enumeration &&
        operands[0].type.unqualified() == operands[1].type.unqualified()) {
        size_t kept = 0;
        for (size_t i = 0; i < candidates.size(); i++) {
            const OverloadCandidate &k = candidates[i];
            bool converts_by_user = false;
            const struct Type &kt = type_table[k.type.unqualified()];
            if (!k.template_index && !k.member && kt.parameter_count == 2) {
                CheckedSpan<const QualifiedType> params =
                    type_table.parameters(k.type.unqualified());
                for (size_t a = 0; a < 2; a++) {
                    size_t pi = a;
                    if (k.reversed)
                        pi = 1 - a;
                    if (implicit_conversion_sequence(operands[a], params[pi],
                                                     true)
                            .kind == ConversionSequence::Form::UserDefined)
                        converts_by_user = true;
                }
            }
            if (!converts_by_user)
                candidates[kept++] = candidates[i];
        }
        candidates.resize(kept);
    }
    /* [over.match.oper]/2, Table 15: a@ is "(a).operator@ (0)" or
       "operator@(a, 0)" */
    OwnedArray<ExpressionMeaning> arguments;
    OwnedArray<SyntaxElement> argument_syntax;
    for (size_t i = 0; i < operands.size(); i++) {
        arguments.append(operands[i]);
        argument_syntax.append(syntax[i]);
    }
    if (postfix) {
        ExpressionMeaning zero = integer_constant(FundamentalType::Int, 0, at);
        arguments.append(zero);
        argument_syntax.append(SyntaxElement{});
    }
    if (r == AnalysisResult::WellFormed && is_comparison(op) &&
        operands.size() == 2 &&
        builtin_comparison_beats_all(operands, candidates))
        return AnalysisResult::WellFormed;
    size_t chosen = 0;
    bool none_viable = false;
    r = best_viable_function(n, candidates, none_value, arguments, chosen,
                             none_viable, true, argument_syntax);
    if (r == AnalysisResult::WellFormed && deleted_copy) {
        /* the deleted copy assignment operator, const X&, is viable for the
           left operand and the class's own type on the right: it is selected,
           or the call ambiguous, or a non-template preferred to a template
           ([over.match.best]/2), unless another operator= binds the right
           operand better: for a non-const lvalue a reference to X less
           cv-qualified than const X& ([over.ics.rank]/3.2.6); a non-const
           rvalue is bound better by an rvalue reference (/3.2.3), which any
           choice but X by value is taken to be */
        bool movable = operands[1].category != ValueCategory::Lvalue &&
                       !operands[1].type.cv().has(cv_const);
        bool better = false;
        if (!none_viable && !operands[0].type.cv().has(cv_const)) {
            const OverloadCandidate &win = candidates[chosen];
            const struct Type &ft = type_table[win.type.unqualified()];
            better = movable;
            if (ft.parameter_count == 1) {
                QualifiedType parameter =
                    type_table.parameters(win.type.unqualified())[0];
                const struct Type &reference =
                    type_table[parameter.unqualified()];
                if (movable)
                    better = parameter.unqualified() !=
                             operands[1].type.unqualified();
                else
                    better = !operands[1].type.cv().has(cv_const) &&
                             reference.kind == Type::Kind::LvalueReference &&
                             reference.operand.unqualified() ==
                                 operands[1].type.unqualified() &&
                             !reference.operand.cv().has(cv_const);
            }
        }
        if (!better)
            return ill_formed(n,
                              "the implicitly-declared copy assignment "
                              "operator is defined as deleted",
                              "class.copy.assign");
    }
    /* [over.match.oper]/9: "If the operator is the operator ,, the unary
       operator &, or the operator ->, and there are no viable functions,
       then the operator is assumed to be the built-in operator": no
       conversion takes part */
    bool address_of = unary_prefix && op == PreprocessingOpOrPunc::Ampersand;
    if (r == AnalysisResult::WellFormed && none_viable && converts &&
        !address_of) {
        /* [over.built]/26: operator!(bool), operator&&(bool, bool) and
           operator||(bool, bool): with no viable operator function the
           built-in operator is selected, and the caller converts the
           operands contextually to bool ([over.match.oper]/10) */
        if (logical)
            return AnalysisResult::WellFormed;
        /* a built-in candidate may be viable through the conversion */
        AnalysisResult br = builtin_via_conversion();
        if (builtin_ambiguous)
            return br;
        if (br != AnalysisResult::IllFormed)
            return br;
        return not_supported_because(n, "over.built",
                                     "no viable operator function while a "
                                     "conversion may allow a built-in one");
    }
    if (r == AnalysisResult::WellFormed && !none_viable && converts &&
        !unary_prefix) {
        /* [over.ics.rank]/2: a viable operator function that binds every
           operand with an exact-match standard conversion sequence beats
           every built-in candidate that must convert a class operand; so
           does one binding a class operand with any standard conversion
           sequence (derived-to-base: operator==(Base, Base) for two of a
           derived class), the built-in's being user-defined (/3.3) */
        const OverloadCandidate &win = candidates[chosen];
        const struct Type &ft = type_table[win.type.unqualified()];
        CheckedSpan<const QualifiedType> params =
            type_table.parameters(win.type.unqualified());
        bool beats_builtin = true;
        for (size_t i = 0; i < arguments.size() && beats_builtin; i++) {
            size_t ai = i;
            if (win.reversed && arguments.size() == 2)
                ai = 1 - i;
            if (win.member && i == 0) {
                /* implicit object parameter: standard binding */
                continue;
            }
            size_t pi = i;
            if (win.member)
                pi = i - 1;
            if (pi >= ft.parameter_count) {
                beats_builtin = false;
                break;
            }
            ConversionSequence seq =
                implicit_conversion_sequence(arguments[ai], params[pi], false);
            bool class_operand =
                type_table[arguments[ai].type.unqualified()].kind ==
                Type::Kind::ClassType;
            /* [over.ics.rank]/4: a non-class operand the function takes by
               a promotion is converted no worse than by any built-in
               candidate, whose best parameter for it is its promoted type
               (llvm's MCRegister == X86::SPL, operator==(unsigned) with
               an enumeration of underlying type unsigned) */
            bool no_worse = false;
            if (seq.kind == ConversionSequence::Form::Standard &&
                seq.rank != 0 && !class_operand) {
                FundamentalType promoted = integral_promotion(arguments[ai]);
                if (auto enumeration = enumeration_of(arguments[ai].type))
                    promoted = enumeration->properties().promoted;
                if (promoted != FundamentalType::None) {
                    ConversionSequence builtin = implicit_conversion_sequence(
                        arguments[ai],
                        QualifiedType::make(type_table.fundamental(promoted),
                                            cv_none),
                        false);
                    no_worse =
                        builtin.kind == ConversionSequence::Form::Standard &&
                        seq.rank <= builtin.rank;
                }
            }
            /* [over.ics.rank]/3.2, [over.built]/15: a pointer operand the
               function takes by a pointer conversion (derived to base) is
               converted no worse than by a built-in candidate unless one
               takes the operand's own pointer type exactly, which needs
               each class operand to convert to that type by a standard
               conversion after its conversion function.  Otherwise the
               function binds the class operand better (a standard sequence
               for the built-in's user-defined one) and beats it (LLVM's
               SCEVUse != const SCEVAddRecExpr *) */
            if (!no_worse && seq.kind == ConversionSequence::Form::Standard &&
                seq.rank != 0 && !class_operand &&
                is_pointer(arguments[ai].type) &&
                !class_operands_convert_to(arguments, arguments[ai].type))
                no_worse = true;
            if (seq.kind != ConversionSequence::Form::Standard ||
                (seq.rank != 0 && !class_operand && !no_worse))
                beats_builtin = false;
        }
        /* [impl.clang] the pointer types of the built-in subscript
           candidates come from conversion functions, not from conversion
           function templates (json's operator ValueType): with an index
           that is no class or pointer and no such function yielding a
           pointer, there is none */
        if (!beats_builtin && op == PreprocessingOpOrPunc::LeftBracket &&
            arguments.size() == 2 &&
            subscript_has_no_builtin(arguments[0].type, arguments[1].type))
            beats_builtin = true;
        /* [impl.clang] a class operand that converts to vector types only,
           beside an arithmetic one, has no built-in candidate (simdutf's
           simd8 & 0x0F) */
        if (!beats_builtin && arguments.size() == 2 &&
            (win.member ||
             (ft.parameter_count &&
              type_table[params[0].unqualified()].kind ==
                  Type::Kind::ClassType &&
              params[0].unqualified() == arguments[0].type.unqualified())) &&
            op != PreprocessingOpOrPunc::LeftBracket &&
            is_arithmetic(arguments[1].type) &&
            converts_to_vectors_only(arguments[0].type))
            beats_builtin = true;
        /* [over.built]/14: a member operator[] binds the object better
           than the built-in subscript, which converts it, and beats it
           when its index converts no worse than to std::ptrdiff_t */
        bool index = false;
        if (arguments.size() == 2) {
            index = is_integral(arguments[1].type) ||
                    unscoped_enumeration(arguments[1].type);
        }
        if (!beats_builtin && op == PreprocessingOpOrPunc::LeftBracket &&
            win.member && ft.parameter_count == 1 && index) {
            ConversionSequence seq =
                implicit_conversion_sequence(arguments[1], params[0], false);
            ConversionSequence builtin = implicit_conversion_sequence(
                arguments[1],
                QualifiedType::make(
                    type_table.fundamental(ptrdiff_fundamental_type()),
                    cv_none),
                false);
            beats_builtin = seq.kind == ConversionSequence::Form::Standard &&
                            builtin.kind == seq.kind &&
                            seq.rank <= builtin.rank;
        }
        /* [over.match.oper]/4: "For the built-in assignment operators,
           conversions of the left operand are restricted as follows: ...
           no user-defined conversions are applied to the left operand to
           achieve a type match with the left-most parameter of a built-in
           candidate": a left operand of class type has no viable built-in
           compound assignment (std::atomic's counter += victim.counter) */
        if (!beats_builtin &&
            compound_assignment_operator(op) != PreprocessingOpOrPunc::Count &&
            !arguments.empty() &&
            type_table[arguments[0].type.unqualified()].kind ==
                Type::Kind::ClassType)
            beats_builtin = true;
        /* [over.built]/13, /17, /18: the built-in *, /, %, <<, >>, &, ^
           and | take arithmetic or integral operands; an operand of a
           class whose conversion functions yield only pointers or classes
           matches none (clang's StreamingDiagnostic << CanonicalDeclPtr,
           operator bool beside operator FunctionDecl *) */
        if (!beats_builtin && arguments.size() == 2 && !unary_prefix &&
            (op == PreprocessingOpOrPunc::Star ||
             op == PreprocessingOpOrPunc::Slash ||
             op == PreprocessingOpOrPunc::Percent ||
             op == PreprocessingOpOrPunc::LessLess ||
             op == PreprocessingOpOrPunc::GreaterGreater ||
             op == PreprocessingOpOrPunc::Ampersand ||
             op == PreprocessingOpOrPunc::Caret ||
             op == PreprocessingOpOrPunc::Bar) &&
            (converts_to_no_arithmetic(referenced_type(arguments[0].type)) ||
             converts_to_no_arithmetic(referenced_type(arguments[1].type))))
            beats_builtin = true;
        if (!beats_builtin)
            return not_supported_because(n, "over.built",
                                         "a viable operator function that may "
                                         "not beat the built-in candidates");
    }
    bool may_convert = member_only && op != PreprocessingOpOrPunc::Equal &&
                       has_conversion_functions(
                           type_table[operands[0].type.unqualified()].entity);
    /* [over.call.object]/2: a call has surrogate call functions only, of
       conversion functions to function pointers or references */
    if (op == PreprocessingOpOrPunc::LeftParenthesis)
        may_convert = converts;
    if (r == AnalysisResult::WellFormed && none_viable && may_convert)
        /* [over.match.oper]/3.3, [over.built]: a conversion may make a
           built-in subscript or a surrogate call viable.  Assignment's
           built-in candidates require a non-class left operand without a
           user-defined conversion, so this does not apply to operator=. */
        return not_supported_because(
            n, "over.match.oper",
            "no viable member operator on a class with conversion functions");
    if (r == AnalysisResult::WellFormed && none_viable &&
        op == PreprocessingOpOrPunc::Equal &&
        operands[0].type.cv().has(cv_const))
        /* the copy assignment operator was found above, so the class
           declares one and ([class.copy.assign]/2-3) no implicit operator=
           is a candidate besides: with a const left operand, whose
           implicit object parameter cannot bind ([over.match.viable]/4),
           none viable is the expression's error; a built-in = has no class
           left operand */
        return ill_formed(n, "no viable overloaded operator= for the operands",
                          "over.match.oper");
    if (r != AnalysisResult::WellFormed || none_viable)
        /* /9: none viable, the built-in operator's meaning (whose rules
           reject an operand of class type) */
        return r;
    const OverloadCandidate &c = candidates[chosen];
    EntityIndex f = c.function;
    if (converts && !c.member && unary_prefix) {
        /* [over.match.best]/2: a non-member's parameter reached by a
           user-defined conversion is no better than the built-in's */
        if (c.template_index)
            return not_supported_because(
                n, "over.built",
                "a unary operator template chosen against built-in conversion "
                "candidates");
        ConversionSequence s = implicit_conversion_sequence(
            arguments[0],
            type_table.parameters(entity_table[f].type.unqualified())[0], true);
        if (s.kind != ConversionSequence::Form::Standard)
            return not_supported_because(n, "over.built",
                                         "a unary non-member operator reached "
                                         "by a user-defined conversion");
    }
    if (c.template_index) {
        /* [temp.inst]/4: the specialization chosen is referenced: its
           definition is instantiated (a candidate's declaration only was,
           in an unevaluated context) */
        OwnedArray<TemplateArgument> deduced;
        OwnedArray<ExpressionMeaning> in_order;
        for (size_t i = 0; i < arguments.size(); i++) {
            if (c.reversed)
                in_order.append(arguments[arguments.size() - 1 - i]);
            else
                in_order.append(arguments[i]);
        }
        /* (a member's object is no argument to deduce from) */
        size_t skip = c.member;
        r = deduce_from_call(n, c.template_index,
                             {in_order.data() + skip,
                              static_cast<uint32_t>(in_order.size() - skip)},
                             deduced);
        if (r != AnalysisResult::WellFormed)
            return r;
        VTRY_SET(r, instantiate(n, function_templates[c.template_index].entity,
                                deduced.data(), deduced.size(), f));
    }
    const Entity &x = entity_table[f];
    const struct Type &type = type_table[x.type.unqualified()];
    CheckedSpan<const QualifiedType> parameters =
        type_table.parameters(x.type.unqualified());
    /* the arguments in the order of the function's parameters: y, x for a
       synthesized candidate (/9: "y == x") */
    OwnedArray<ExpressionMeaning> ordered;
    OwnedArray<SyntaxElement> ordered_syntax;
    for (size_t i = 0; i < arguments.size(); i++) {
        size_t k = i;
        if (c.reversed)
            k = arguments.size() - 1 - i;
        ordered.append(arguments[k]);
        ordered_syntax.append(argument_syntax[k]);
    }
    /* [over.built]/18-22: a compound assignment's built-in left operand is
       an arithmetic or pointer lvalue, which no enumeration binds, and a
       scoped enumeration converts to no arithmetic operand of another
       operator ([dcl.enum]/10): no built-in candidate competes (the
       comparisons of /16 do) */
    bool no_builtin =
        compound_assignment_operator(op) != PreprocessingOpOrPunc::Count &&
        type_table[operands[0].type.unqualified()].kind ==
            Type::Kind::Enumeration;
    for (const ExpressionMeaning &operand : operands) {
        if (!is_comparison(op) && scoped_enumeration(operand.type))
            no_builtin = true;
    }
    if (!any_class && !no_builtin) {
        /* /3.3: the built-in candidates of an enumeration operand convert
           it by an integral promotion or conversion, except the
           comparisons' of the enumeration type T itself (bool
           operator<(T, T), [over.built]/16), which are left out when "the
           same parameter-type-list as any non-member candidate": chosen
           only when better than any of them */
        for (size_t i = 0; i < ordered.size(); i++) {
            ConversionSequence s =
                implicit_conversion_sequence(ordered[i], parameters[i], true);
            if (s.kind != ConversionSequence::Form::Standard || s.rank != 0)
                return not_supported_because(
                    n, "over.built",
                    "a built-in candidate chosen without exact match on every "
                    "operand");
        }
        if (is_comparison(op) && operands.size() == 2 &&
            operands[0].type.unqualified() == operands[1].type.unqualified() &&
            (type.parameter_count != 2 ||
             stripped(parameters[0]) != operands[0].type.unqualified() ||
             stripped(parameters[1]) != operands[1].type.unqualified()))
            return not_supported_because(
                n, "over.built",
                "a built-in candidate against a non-member operator on an "
                "enumeration");
    }
    bool from_three_way = c.rewritten && x.details().implemented ==
                                             PreprocessingOpOrPunc::Spaceship;
    /* (the outermost operator's: the rewritten (x <=> y) @ 0 resolves an
       operator of its own) */
    if (overloaded_operator_depth == 1)
        operator_from_three_way = from_three_way;
    if (from_three_way && !any_class)
        /* an enumeration's built-in candidates against a rewritten one */
        return not_supported_because(
            n, "over.match.oper",
            "a rewritten operator candidate on enumeration operands only");
    if (c.rewritten && !from_three_way) {
        /* /9: "If a rewritten operator== candidate is selected by overload
           resolution for an operator @, its return type shall be cv bool" */
        QualifiedType result =
            QualifiedType::make(type.operand.unqualified(), cv_none);
        auto result_enum = enumeration_of(result);
        /* [impl.clang] an integral or unscoped enumeration type is accepted
           too (V8's `int operator==`), with a warning there: != converts it
           to bool below, == keeps it.  Not in a substitution, where clang
           takes the expression as invalid ([temp.deduct]/8) */
        bool accepted_extension =
            !substituting &&
            (is_integral(result) || (result_enum && !result_enum->scoped()));
        if (fundamental_of(result) != FundamentalType::Bool &&
            !accepted_extension)
            return ill_formed(n,
                              "a rewritten operator== candidate selected by "
                              "overload resolution shall have the return type "
                              "cv bool",
                              "over.match.oper");
    }
    EntityIndex object_class = type_table[ordered[0].type.unqualified()].entity;
    if (c.member) {
        if (!accessible(f, object_class))
        /* [class.access]/4: "access control is applied to the function
               selected by overload resolution" */
        {
            VTRY(denied,
                 access_error(n,
                              "a private or protected member's name can be "
                              "used only by members and friends of the class "
                              "in which it is declared",
                              "class.access"));
        }
    }
    /* [dcl.fct.def.delete]/2 */
    VTRY_SET(r, deleted_use(at, f));
    if (c.member && x.trivial_assignment &&
        op == PreprocessingOpOrPunc::Equal && operands.size() == 2 &&
        operands[0].category == ValueCategory::Lvalue &&
        !operands[0].type.cv().any(cv_const | cv_volatile) &&
        !operands[1].type.cv().has(cv_volatile) &&
        operands[0].type.unqualified() == operands[1].type.unqualified())
        /* [class.copy.assign]/9: selected and accessible, a trivial one
           copies the bytes: the built-in assignment's meaning, as for a
           trivial one that is no entity (class_assignment) */
        return AnalysisResult::WellFormed;
    ExpressionMeaning callee;
    callee.type = x.type;
    callee.category = ValueCategory::Lvalue;
    callee.evaluation = Constness::Constant;
    callee.entity = f;
    SemanticIndex object = {};
    EntityIndex member = {};
    if (c.member) {
        /* [over.binary]/1: "If a member function is selected, the expression
           is interpreted as x . operator @ ( y )" */
        ExpressionMeaning e = ordered[0];
        /* [class.access.base]/6: a member a using-declaration of the
           object's class names: the object converts to the naming class,
           and from it to the member's class regardless of the bases'
           access (the using-declaration's own was checked) */
        bool by_using = x.nonstatic_member && x.enclosing != object_class &&
                        entity_table.bound_by_using(object_class, x.name);
        if (by_using)
            VTRY_SET(r, to_base(at, x.enclosing, e, false, true));
        ExpressionMeaning address;
        address.type =
            QualifiedType::make(type_table.pointer_to(e.type), cv_none);
        address.category = ValueCategory::Prvalue;
        address.evaluation = Constness::NotConstant;
        address.node =
            expression_node(SemanticNode::Kind::Address, address, at, e.node);
        if (x.nonstatic_member && x.enclosing != object_class && !by_using) {
            /* [over.match.funcs]/4: the implicit object argument
               designates the selected function's base class subobject. */
            QualifiedType base = QualifiedType::make(
                entity_table[x.enclosing].type.unqualified(), e.type.cv());
            QualifiedType pointer =
                QualifiedType::make(type_table.pointer_to(base), cv_none);
            VTRY_SET(r, pointer_to_base(at, object_class, x.enclosing, pointer,
                                        address));
        }
        object = address.node;
        member = f;
        if (!x.nonstatic_member) {
            /* [over.match.funcs]/4: a static member function: the object
               expression is evaluated and discarded */
            callee.node = expression_node(SemanticNode::Kind::Entity, callee,
                                          at, f.index());
            callee.node = expression_node(SemanticNode::Kind::Comma, callee, at,
                                          e.node, callee.node);
            object = {};
            member = {};
        }
    } else {
        /* "Otherwise, if a non-member function is selected, the expression
           is interpreted as operator @ ( x , y )" */
        callee.node =
            expression_node(SemanticNode::Kind::Entity, callee, at, f.index());
    }
    /* the arguments for the parameters: a member's object is not one */
    OwnedArray<ExpressionMeaning> call_arguments;
    OwnedArray<SyntaxElement> call_syntax;
    for (size_t i = 0; i < ordered.size(); i++) {
        if (c.member && i == 0)
            continue;
        call_arguments.append(ordered[i]);
        call_syntax.append(ordered_syntax[i]);
    }
    if (contains_placeholder(entity_table[f].type)) {
        VTRY(ur, undeduced_use(at, f));
        callee.type = entity_table[f].type;
        if (callee.node)
            callee.node =
                semantics.with(callee.node, [&](SemanticNode &changed) {
                    changed.type = callee.type;
                });
    }
    ScopedValue<EntityIndex> callee_scope(explicit_object_callee, f);
    VTRY_SET(r, call_with(n, callee, entity_table[f].type, object, member,
                          call_syntax, call_arguments, m, true));
    if (from_three_way) {
        /* /8: "If a rewritten operator<=> candidate is selected by overload
           resolution for an operator @, x @ y is interpreted as 0 @ (y <=>
           x) if the selected candidate is a synthesized candidate with
           reversed order of parameters, or (x <=> y) @ 0 otherwise, using
           the selected rewritten operator<=> candidate." */
        ExpressionMeaning zero = integer_constant(FundamentalType::Int, 0, at);
        zero.zero_literal = true;
        ExpressionMeaning three = m;
        ExpressionMeaning *left = &three, *right = &zero;
        if (c.reversed) {
            left = &zero;
            right = &three;
        }
        if (fundamental_of(three.type) == FundamentalType::None) {
            OwnedArray<ExpressionMeaning> cmp_ops;
            OwnedArray<SyntaxElement> cmp_syn;
            cmp_ops.append(*left);
            cmp_ops.append(*right);
            cmp_syn.append(SyntaxElement{});
            cmp_syn.append(SyntaxElement{});
            bool cmp_handled = false;
            VTRY_SET(r, overloaded_operator(n, at, op, false, cmp_syn, cmp_ops,
                                            cmp_handled, m));
            if (!cmp_handled)
                return not_supported_because(
                    n, "over.match.oper",
                    "a comparison rewritten through operator<=> with no "
                    "handled operator");
            handled = true;
            return AnalysisResult::WellFormed;
        }
        r = operand_value(n, *left);
        if (r == AnalysisResult::WellFormed)
            r = operand_value(n, *right);
        if (r == AnalysisResult::WellFormed)
            r = comparison(n, op, *left, *right, m);
        VTRY_SET(r, binary_built(r, at, op, *left, *right, m));
    }
    if (c.rewritten && op == PreprocessingOpOrPunc::ExclamationEqual) {
        /* /9: x != y is "!(x == y)", or "!(y == x)" */
        VTRY_SET(r, contextual_bool(n, m));
        ExpressionMeaning negated;
        negated.type = QualifiedType::make(
            type_table.fundamental(FundamentalType::Bool), cv_none);
        negated.category = ValueCategory::Prvalue;
        /* a constant expression where the call is one ([expr.const]) */
        negated.evaluation = m.evaluation;
        negated.node =
            expression_node(SemanticNode::Kind::Unary, negated, at, m.node, 0,
                            PreprocessingOpOrPunc::Exclamation);
        m = negated;
    }
    handled = true;
    return AnalysisResult::WellFormed;
}

AnalysisResult SemanticAnalysis::unary_operator_function(
    SyntaxRef n, TokenIndex at, PreprocessingOpOrPunc op, bool postfix,
    SyntaxElement s, ExpressionMeaning &operand, bool &handled)
{
    OwnedArray<SyntaxElement> syntax;
    OwnedArray<ExpressionMeaning> operands;
    syntax.append(s);
    operands.append(operand);
    ExpressionMeaning result;
    AnalysisResult r = overloaded_operator(n, at, op, postfix, syntax, operands,
                                           handled, result);
    /* not handled with a result: the operand converted for the built-in
       operator ([over.built]) */
    if (r == AnalysisResult::WellFormed && (handled || result.node))
        operand = result;
    return r;
}

AnalysisResult SemanticAnalysis::binary_operator_function(
    SyntaxRef n, TokenIndex at, PreprocessingOpOrPunc op,
    SyntaxElement left_syntax, ExpressionMeaning &left,
    SyntaxElement right_syntax, ExpressionMeaning &right, bool &handled,
    ExpressionMeaning &m)
{
    OwnedArray<SyntaxElement> syntax;
    OwnedArray<ExpressionMeaning> operands;
    syntax.append(left_syntax);
    operands.append(left);
    syntax.append(right_syntax);
    operands.append(right);
    AnalysisResult r =
        overloaded_operator(n, at, op, false, syntax, operands, handled, m);
    if (r == AnalysisResult::WellFormed && !handled &&
        (op == PreprocessingOpOrPunc::LeftBracket ||
         compound_assignment_operator(op) != PreprocessingOpOrPunc::Count)) {
        /* a subscript's or compound assignment's operands converted for the
           built-in operator */
        left = operands[0];
        right = operands[1];
    }
    return r;
}

/* [class.copy.assign]/2, /4, [class.member.lookup]/4: c's copy and move
   assignment operators, implicit where c declares no operator=, hide a
   base's operator= that takes c (a CRTP base's operator=(Derived)).  (The
   base's others are hidden too; they are left, standing in for the
   implicit operators that call them) */
void SemanticAnalysis::remove_hidden_assignments(
    EntityIndex c, OwnedArray<EntityIndex> &members) const
{
    TypeIndex self = entity_table[c].type.unqualified();
    size_t kept = 0;
    for (EntityIndex f : members) {
        TypeIndex function = entity_table[f].type.unqualified();
        if (type_table[function].parameter_count == 1) {
            QualifiedType p = type_table.parameters(function)[0];
            const struct Type &t = type_table[p.unqualified()];
            if (t.kind == Type::Kind::LvalueReference ||
                t.kind == Type::Kind::RvalueReference)
                p = t.operand;
            if (p.unqualified() == self)
                continue;
        }
        members[kept++] = f;
    }
    members.resize(kept);
}

/*
 * [over.match.oper] (P2468R2, C++23's /4, which clang applies to C++20): a
 * function or function template F named operator== is a rewrite target
 * with first operand o unless a search for operator!= in a scope S finds
 * one that would correspond to F if its name were operator== (the same
 * parameter-type-list and qualifiers; for templates equivalent ones,
 * [temp.over.link]/7).  S is the class of o when F is a member, else the
 * namespace F is a member of (not one a using-declaration named it in).
 * A search is of S alone: no inline namespace, no base.
 */
bool SemanticAnalysis::rewrite_target(const OverloadCandidate &c,
                                      QualifiedType first_operand)
{
    EntityIndex f = c.function;
    if (c.template_index)
        f = function_templates[c.template_index].entity;
    EntityIndex scope = entity_table[f].enclosing;
    if (c.member) {
        const struct Type *o = &type_table[first_operand.unqualified()];
        if (o->kind == Type::Kind::LvalueReference ||
            o->kind == Type::Kind::RvalueReference)
            o = &type_table[o->operand.unqualified()];
        if (o->kind != Type::Kind::ClassType)
            return true;
        scope = o->entity;
    } else {
        while (scope && !is_namespace(scope))
            scope = entity_table[scope].enclosing;
    }
    EntityIndex g = entity_table.find(
        scope, operator_name(PreprocessingOpOrPunc::ExclamationEqual));
    if (!g)
        return true;
    const struct Type &fp = type_table[entity_table[f].type.unqualified()];
    if (c.template_index) {
        const FunctionTemplate &own = function_templates[c.template_index];
        /* (the templates g, or one it shadows, holds: not
           function_template_overloads', which adds the inline
           namespaces') */
        const RecordChains &chains = held_templates();
        for (EntityIndex h = g; h;
             h = entity_table[h].details().using_shadow_of)
            for (uint32_t i = chains.first(h); i; i = chains.after(i)) {
                const FunctionTemplate &other =
                    function_templates[TemplateRef::from_number(i)];
                if (other.unusable || other.is_class || other.is_alias ||
                    other.is_variable)
                    continue;
                if (equivalent_template(
                        own, other.declaration, other.first_parameter,
                        other.parameter_count, entity_table[other.entity].type))
                    return false;
            }
        return true;
    }
    OwnedArray<EntityIndex> functions;
    if (entity_table[g].kind == Entity::Kind::Function)
        overload_set(g, functions);
    for (const TemplateNameFunction &named : template_name_functions)
        if (named.name == g)
            functions.append(named.function);
    for (EntityIndex other : functions) {
        const struct Type &gp =
            type_table[entity_table[other].type.unqualified()];
        if (entity_table[other].kind == Entity::Kind::Function &&
            same_parameters(type_table, entity_table[f].type.unqualified(),
                            entity_table[other].type.unqualified()) &&
            fp.function_cv == gp.function_cv &&
            fp.function_ref == gp.function_ref)
            return false;
    }
    return true;
}

} // namespace cplusplus
