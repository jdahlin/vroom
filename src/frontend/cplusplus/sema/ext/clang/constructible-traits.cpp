/*
 * constructible-traits.cpp: [ext:clang_type_traits] __is_constructible(T,
 * Args...) and __is_nothrow_constructible(T, Args...), the traits libc++'s
 * <__type_traits/is_constructible.h> and is_nothrow_constructible.h use
 * when __has_builtin says they exist.
 *
 * [meta.unary.prop] is_constructible: "the variable definition T t(declval<
 * Args>()...); is well-formed"; is_nothrow_constructible: "is_constructible
 * is true and the variable definition is known not to throw any
 * exceptions" (clang also asks T's destructor not to throw).  The
 * definition is analysed as the program would: a class by its
 * constructors' overload resolution (construct), anything else by
 * initialize_with, and what it makes ill-formed is no error but "false"
 * ([temp.deduct]/8's way: the diagnostics are taken back).  What the
 * analysis has no rule for (parenthesized aggregate initialization,
 * arrays with arguments) is unsupported, not a guess.
 */
#include "../../../cplusplus-internal.h"
#include "frontend/cplusplus/sema.h"
#include "frontend/cplusplus/sema/class.h"
#include "frontend/cplusplus/syntax-parts.h"
#include "common/span.h"

namespace cplusplus
{

bool sema::Function::non_throwing_as_declared(
    const SemanticAnalysis &analysis) const
{
    const Entity &x = analysis.entity_table[id];
    if (analysis.tokens.files.behavior.has(
            LanguageFeature::ExceptionSpecificationInType))
        return analysis.type_table[x.type.unqualified()].non_throwing;
    return x.exceptions.allows == ExceptionSpecification::Allowance::None;
}

/* whether a parenthesized list of arguments would initialize an array
   element of aggregate c from an array */
bool SemanticAnalysis::array_from_array(
    sema::Class c, const OwnedArray<ExpressionMeaning> &arguments) const
{
    size_t i = 0;
    for (sema::Base base : c.bases(*this)) {
        (void)base;
        i++;
    }
    for (sema::Field field : c.data_members(*this)) {
        if (field.unnamed_bit_field(*this))
            continue;
        if (i >= arguments.size())
            break;
        if (as_array_type(field.type(*this)) &&
            as_array_type(arguments[i].type))
            return true;
        i++;
    }
    return false;
}

/* [class.dtor]: whether an object of class c can be destroyed: its
   destructor is neither deleted nor inaccessible here; throws is set when
   the destructor can throw ([except.spec]) */
bool SemanticAnalysis::class_destructible(sema::Class c, bool &throws) const
{
    Optional<sema::Function> f = destructor_of(c);
    throws |= f && !function_of(index_of(f)).non_throwing_as_declared(*this);
    return !temporary_destructor_unusable(c);
}

/* [except.spec]/7: whether the default member initializer of member e can
   throw, as default_member_initializer found it when the constructor that
   uses it was defined; false when it was not analysed or has no rule */
bool SemanticAnalysis::default_initializer_throws(sema::Field e, bool &throws)
{
    switch (entity_table[e].details().initializer_throws) {
    case EntityDetails::InitializerException::CannotThrow:
        throws = false;
        return true;
    case EntityDetails::InitializerException::MayThrow:
        throws = true;
        return true;
    default:
        return false;
    }
}

/* [except.spec]/8-9: whether the implicit constructor f of its class
   (default, or copy: one parameter) can throw, one of its subobjects'
   constructors it calls being potentially-throwing; known is false when a
   default member initializer or an overload would have to be analysed */
bool SemanticAnalysis::implicit_constructor_throws(sema::Function f,
                                                   bool &known)
{
    const sema::Class c = class_of(entity_table[f].enclosing);
    const Entity &x = entity_table[f];
    const bool copies = !x.details().inherited_constructor &&
                        type_table[x.type.unqualified()].parameter_count != 0;
    if (x.exceptions.written || copies)
        return !function_of(f).non_throwing_as_declared(*this);
    /* [except.spec]/8: an inheriting constructor invokes the inherited one
       and default-initializes the other subobjects */
    EntityIndex from;
    if (EntityIndex inherited = x.details().inherited_constructor) {
        bool throws = !function_of(inherited).non_throwing_as_declared(*this);
        if (entity_table[inherited].implicit)
            throws = implicit_constructor_throws(function_of(inherited), known);
        if (throws || !known)
            return throws;
        for (sema::Base b : c.bases(*this))
            if (scope_of(element_class(b.type(*this))) ==
                entity_table[inherited].enclosing)
                from = b;
    }
    if (!entity_table[f].definition)
        analyse_postponed_body(f);
    const uint32_t first = entity_table[c].first_member;
    const uint32_t count = entity_table[c].member_count;
    for (EntityIndex e : class_members.run(first, count)) {
        if (!entity_table[e].details().default_initializer)
            continue;
        bool throws = false;
        known = default_initializer_throws(field_of(e), throws);
        if (throws || !known)
            return throws;
    }
    return !judge_special_member(c, ImplicitMember::DefaultConstructor, {},
                                 field_or_none(from))
                .non_throwing;
}

/* whether class c has a default member initializer and is a member of a
   class whose definition is not complete */
bool SemanticAnalysis::default_initializer_pending(sema::Class c) const
{
    Optional<sema::Class> cls = as_class(c);
    if (!cls)
        return false;
    bool has = false;
    for (EntityIndex member : cls->members(*this)) {
        if (entity_table[member].details().default_initializer) {
            has = true;
            break;
        }
    }
    if (!has)
        return false;
    for (sema::Scope e = c.enclosing(*this); !e.global(); e = e.parent(*this)) {
        Optional<sema::Class> enc = as_class(e);
        if (!enc)
            break;
        if (!enc->complete(*this))
            return true;
    }
    return false;
}

/* whether the argument's class is class c or derives from it */
bool SemanticAnalysis::same_or_derived_class(const ExpressionMeaning &a,
                                             sema::Class c)
{
    const struct Type &k = type_table[a.type.unqualified()];
    if (k.kind != Type::Kind::ClassType)
        return false;
    bool ambiguous = false;
    return k.entity == c || base_step(class_or_none(k.entity), c, ambiguous);
}

/* [temp.deduct]/8's way: the initialization of type from a, whose failure
   is no error (ok false, what it issued taken back) */
AnalysisResult
SemanticAnalysis::try_initialization(SyntaxRef n, ExpressionMeaning &a,
                                     QualifiedType type, InitForm form,
                                     InitializedValue &made, bool &ok)
{
    return try_unevaluated(
        [&]() { return initialize_with(n, a, type, form).into(made); }, ok);
}

/* the declaration T t(a...), whether it can throw or whether it calls a
   function, as the traits ask; value is set when the analysis has an answer */
AnalysisResult
SemanticAnalysis::constructible_types(SyntaxRef n, QualifiedType t,
                                      CheckedSpan<const QualifiedType> types,
                                      ConstructionTrait asked, bool &value)
{
    auto count = types.size();
    const bool nothrow = asked == ConstructionTrait::Nothrow;
    value = false;
    const struct Type k = type_table[t.unqualified()];
    /* [dcl.init]: no object of these types is made */
    if (k.kind == Type::Kind::Function ||
        fundamental_of(t) == FundamentalType::Void)
        return AnalysisResult::WellFormed;
    if (k.kind == Type::Kind::Array) {
        /* an array of unknown bound has no object to make */
        if (!k.bound_known)
            return AnalysisResult::WellFormed;
        if (count) {
            /* before C++20 (P0960R3), an array cannot be parenthesized-
               initialized from arguments; in C++20+, more arguments than the
               bound or an array argument (copy/move construction of an array)
               is ill-formed */
            if (tokens.files.behavior.edition < StandardEdition::Cplusplus20 ||
                count > k.bound)
                return AnalysisResult::WellFormed;
            if (count == 1) {
                QualifiedType arg = types[0];
                const struct Type &ak = type_table[arg.unqualified()];
                if (ak.kind == Type::Kind::LvalueReference ||
                    ak.kind == Type::Kind::RvalueReference)
                    arg = ak.operand;
                if (type_table[arg.unqualified()].kind == Type::Kind::Array)
                    return AnalysisResult::WellFormed;
            }
            return not_supported_because(n, "dcl.init.aggr",
                                         "a constructibility trait: an array "
                                         "initialized from arguments");
        }
        return constructible_types(n, k.operand, {}, asked, value);
    }
    bool reference = k.kind == Type::Kind::LvalueReference ||
                     k.kind == Type::Kind::RvalueReference;
    if (reference && count != 1)
        return AnalysisResult::WellFormed;
    if (abstract_class(t))
        return AnalysisResult::WellFormed;
    OwnedArray<ExpressionMeaning> arguments;
    for (QualifiedType type : types)
        arguments.append(declval_meaning(type));
    bool is_class = k.kind == Type::Kind::ClassType;
    Optional<sema::Class> cls = as_class(t);
    if (is_class && !cls)
        return not_supported_because(
            n, "dcl.init",
            "a constructibility trait of a class that has no size");
    EntityIndex c = {};
    if (cls) {
        c = cls->index();
        /* [meta.unary.prop]/1: a member class deferred while an argument
           of its specialization is being defined (CRTP: llvm's
           PostOrderTraversalBase<D>::StackEntry in a SmallVector) is
           defined here */
        complete_for_trait(class_of(c));
        /* [temp.inst]/2: one that waits for the class being defined is
           required complete here (libc++'s allocator of a container's
           element) */
        uint32_t record = entity_table[c].instantiation.number();
        if (record && !cls->defined(*this) && !cls->complete(*this) &&
            !instantiations[InstantiationRef::from_number(record)].defining &&
            instantiations[InstantiationRef::from_number(record)]
                    .specialization == c) {
            Optional<sema::Declared> done = declared_or_none(c);
            VTRY(defined, define_class_outside(n, record - 1, done));
        }
        if (!cls->complete(*this))
            return not_supported_because(
                n, "dcl.init",
                "a constructibility trait of a class that has no size");
        bool throws = false;
        if (!class_destructible(class_of(c), throws))
            return AnalysisResult::WellFormed;
        /* [impl.clang] the variable's destruction counts too */
        if ((throws && nothrow) ||
            (asked == ConstructionTrait::Trivial && destroys(class_of(c))))
            return AnalysisResult::WellFormed;
        /* [class.mem]/6: a default member initializer is a complete-class
           context of the outermost enclosing class: while that class is
           being defined, the nested class cannot be default-constructed
           (clang: it is not constructible yet) */
        if (!count && default_initializer_pending(class_of(c)))
            return AnalysisResult::WellFormed;
        /* [dcl.init]/17.6.2.2: an aggregate is initialized from a
           parenthesized list since C++20 only (P0960R3), where nothing
           converts a lone argument to it */
        if (cls->aggregate(*this) && count &&
            (count != 1 || !is_class_type(arguments[0].type))) {
            if (tokens.files.behavior.edition < StandardEdition::Cplusplus20)
                return AnalysisResult::WellFormed;
            /* [dcl.init]/17.5: an array is not initialized by an
               expression (a declval is no string literal) */
            if (array_from_array(cls.value(), arguments))
                return AnalysisResult::WellFormed;
            InitializedValue made;
            bool ok = false;
            VTRY(listed, with_value(unrelated_access_context, true, [&]() {
                     return try_unevaluated(
                         [&]() {
                             return parenthesized_aggregate_initialization(
                                 n, t, arguments, made);
                         },
                         ok);
                 }));
            if (!ok || asked == ConstructionTrait::Trivial)
                return AnalysisResult::WellFormed;
            value = true;
            if (!nothrow)
                return AnalysisResult::WellFormed;
            bool throwing = false;
            VTRY(t_r, potentially_throwing(n, made.node, throwing));
            value = !throwing;
            return AnalysisResult::WellFormed;
        }
    } else if (!count && !reference) {
        /* a scalar: value-initialized */
        value = true;
        return AnalysisResult::WellFormed;
    } else if (count > 1) {
        return AnalysisResult::WellFormed;
    }
    ExpressionMeaning m;
    InitializedValue made;
    bool ok = false;
    AnalysisResult r = AnalysisResult::WellFormed;
    if (is_class) {
        r = with_value(unrelated_access_context, true, [&]() {
            return try_unevaluated(
                [&]() {
                    return class_direct_initialization(n, class_of(c),
                                                       arguments, m);
                },
                ok);
        });
    } else {
        r = with_value(unrelated_access_context, true, [&]() {
            return try_initialization(n, arguments[0], t, InitForm::Direct,
                                      made, ok);
        });
    }
    if (!ok)
        return r;
    value = true;
    if (asked == ConstructionTrait::Possible)
        return AnalysisResult::WellFormed;
    SemanticIndex node = made.node;
    if (is_class)
        node = m.node;
    if (asked == ConstructionTrait::Trivial) {
        Triviality calls = operation_triviality(node);
        if (calls == Triviality::Unknown)
            return not_supported_because(
                n, "meta.unary.prop",
                "a trivial-constructibility trait whose triviality is unknown");
        value = calls == Triviality::Trivial;
        return AnalysisResult::WellFormed;
    }
    bool throwing = false;
    VTRY_SET(r, potentially_throwing(n, node, throwing));
    value = !throwing;
    return AnalysisResult::WellFormed;
}

/* ( type-id ..._opt , ... ): __is_constructible(T, Args...),
   __is_nothrow_constructible(T, Args...) and
   __is_trivially_constructible(T, Args...) */
AnalysisResult SemanticAnalysis::clang_constructible_trait(
    SyntaxRef n, ConstructionTrait asked, ExpressionMeaning &m)
{
    OwnedArray<SyntaxElement> written;
    OwnedArray<bool> expansion;
    OwnedArray<SyntaxElement> part;
    listed_elements(n, part);
    for (uint32_t i = 2; i + 1 < n.size(); i++) {
        if (part[i].is(PreprocessingOpOrPunc::Comma))
            continue;
        if (part[i].is(PreprocessingOpOrPunc::Ellipsis)) {
            if (written.empty() || expansion.back())
                return not_supported_because(
                    n, "temp.variadic",
                    "a constructibility trait with a misplaced ellipsis");
            expansion.back() = true;
            continue;
        }
        if (!part[i].is(SyntaxKind::TypeId))
            return not_supported_because(
                n, "ext.clang",
                "a constructibility trait argument that is not a type");
        written.append(part[i]);
        expansion.append(false);
    }
    if (written.empty() || expansion[0])
        return not_supported_because(n, "ext.clang",
                                     "a constructibility trait with no type or "
                                     "with a pack as the first argument");
    /* (a trait's arguments are no template argument list) */
    for (size_t w = 0; w < written.size(); w++)
        if (expansion[w] && dedup_pack_pattern(written[w]))
            return not_supported_because(
                n, "ext.clang",
                "__builtin_dedup_pack expanded in a type trait");
    OwnedArray<QualifiedType> types;
    bool dependent = false;
    VTRY(r, builtin_template_types(n, written, expansion, 0, types, dependent));
    if (dependent)
        return not_supported_because(
            n, "temp.dep.constexpr",
            "a constructibility trait of dependent types");
    bool value = false;
    VTRY_SET(r, constructible_types(
                    n, types[0],
                    {types.data() + 1, static_cast<uint32_t>(types.size() - 1)},
                    asked, value));
    m = integer_constant(FundamentalType::Bool, value, n.first_token());
    return AnalysisResult::WellFormed;
}

} // namespace cplusplus
