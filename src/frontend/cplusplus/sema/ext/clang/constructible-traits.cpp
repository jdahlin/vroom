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
#include "frontend/cplusplus/syntax-parts.h"
#include "common/span.h"

namespace cplusplus
{

bool SemanticAnalysis::declared_non_throwing(EntityIndex f) const
{
    const Entity &x = entity_table[f];
    if (tokens.files.behavior.has(
            LanguageFeature::ExceptionSpecificationInType))
        return type_table[x.type.unqualified()].non_throwing;
    return x.exceptions.allows == ExceptionSpecification::Allowance::None;
}

/* [class.dtor]: whether an object of class c can be destroyed: its
   destructor is neither deleted nor inaccessible here; throws is set when
   the destructor can throw ([except.spec]) */
bool SemanticAnalysis::class_destructible(EntityIndex c, bool &throws) const
{
    EntityIndex f = destructor_of(c);
    throws |= f && !declared_non_throwing(f);
    return !temporary_destructor_unusable(c);
}

/* [except.spec]/7: whether the default member initializer of member e can
   throw, as default_member_initializer found it when the constructor that
   uses it was defined; false when it was not analysed or has no rule */
bool SemanticAnalysis::default_initializer_throws(EntityIndex e, bool &throws)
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
bool SemanticAnalysis::implicit_constructor_throws(EntityIndex f, bool &known)
{
    EntityIndex c = entity_table[f].enclosing;
    const Entity &x = entity_table[f];
    const bool copies = !x.details().inherited_constructor &&
                        type_table[x.type.unqualified()].parameter_count != 0;
    if (x.exceptions.written || copies)
        return !declared_non_throwing(f);
    /* [except.spec]/8: an inheriting constructor invokes the inherited one
       and default-initializes the other subobjects */
    EntityIndex from;
    if (EntityIndex inherited = x.details().inherited_constructor) {
        bool throws = !declared_non_throwing(inherited);
        if (entity_table[inherited].implicit)
            throws = implicit_constructor_throws(inherited, known);
        if (throws || !known)
            return throws;
        for (EntityIndex b : bases_of(c))
            if (element_class(entity_table[b].type) ==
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
        known = default_initializer_throws(e, throws);
        if (throws || !known)
            return throws;
    }
    return !judge_special_member(c, ImplicitMember::DefaultConstructor, {},
                                 from)
                .non_throwing;
}

/* whether class c has a default member initializer and is a member of a
   class whose definition is not complete */
bool SemanticAnalysis::default_initializer_pending(EntityIndex c) const
{
    const Entity &x = entity_table[c];
    bool has = false;
    for (uint32_t i = 0; i < x.member_count && !has; i++) {
        const Entity &m = entity_table[class_members[x.first_member + i]];
        if (m.details().default_initializer)
            has = true;
    }
    if (!has)
        return false;
    for (EntityIndex e = x.enclosing;
         e && entity_table[e].kind == Entity::Kind::ClassType;
         e = entity_table[e].enclosing)
        if (!entity_table[e].details().size)
            return true;
    return false;
}

/* whether the argument's class is class c or derives from it */
bool SemanticAnalysis::same_or_derived_class(const ExpressionMeaning &a,
                                             EntityIndex c)
{
    const struct Type &k = type_table[a.type.unqualified()];
    if (k.kind != Type::Kind::ClassType)
        return false;
    bool ambiguous = false;
    return k.entity == c || base_step(k.entity, c, ambiguous);
}

/* [temp.deduct]/8's way: the initialization of type from a, whose failure
   is no error (ok false, what it issued taken back) */
AnalysisResult
SemanticAnalysis::try_initialization(SyntaxRef n, ExpressionMeaning &a,
                                     QualifiedType type, InitForm form,
                                     InitializedValue &made, bool &ok)
{
    ok = false;
    SubstitutionMark mark = mark_substitution();
    substituting++;
    unevaluated++;
    AnalysisResult r = initialize_with(n, a, type, form).into(made);
    unevaluated--;
    substituting--;
    if (r == AnalysisResult::IllFormed && undo_substitution(mark))
        return AnalysisResult::WellFormed;
    ok = r == AnalysisResult::WellFormed;
    return r;
}

/* [dcl.init]/17.6.2.2 (C++20): an aggregate initialized by
   ( expression-list ): its elements, in order, copy-initialized from the
   arguments, without narrowing checks, the rest from a default member
   initializer or value-initialized; too many arguments is ill-formed.  Elements the
   analysis has no rule for (bases, bit-fields, arrays, class types left
   value-initialized) are unsupported. */
AnalysisResult SemanticAnalysis::aggregate_paren_initialization(
    SyntaxRef n, EntityIndex c, OwnedArray<ExpressionMeaning> &arguments,
    bool nothrow, bool &value)
{
    value = false;
    const Entity x = entity_table[c];
    if (x.details().virtual_base_count)
        /* [dcl.init.aggr]/1: no aggregate */
        return AnalysisResult::WellFormed;
    OwnedArray<EntityIndex> elements;
    /* [dcl.init.aggr]/2: the direct base classes first, in order */
    for (EntityIndex base_index : bases_of(x))
        elements.append(base_index);
    for (EntityIndex e : members_of(x)) {
        const Entity &m = entity_table[e];
        if (m.kind != Entity::Kind::Variable || !m.nonstatic_member ||
            m.base_subobject)
            continue;
        if (m.bit_field || !m.name)
            return not_supported_because(n, "dcl.init.aggr",
                                         "a constructibility trait: aggregate "
                                         "with a bit-field or unnamed member");
        elements.append(e);
        /* a union initializes its first member */
        if (x.union_)
            break;
    }
    if (arguments.size() > elements.size())
        return AnalysisResult::WellFormed;
    OwnedArray<SemanticIndex> nodes;
    /* an element left to value-initialization that cannot be, or throws */
    bool rest = true;
    for (size_t i = 0; i < elements.size(); i++) {
        const Entity &m = entity_table[elements[i]];
        if (i >= arguments.size()) {
            if (x.union_)
                break;
            Type::Kind kind = type_table[m.type.unqualified()].kind;
            if (kind == Type::Kind::LvalueReference ||
                kind == Type::Kind::RvalueReference)
                return AnalysisResult::WellFormed;
            if ((kind == Type::Kind::ClassType || kind == Type::Kind::Array) &&
                !m.details().default_initializer) {
                bool one = false;
                ConstructionTrait asked = ConstructionTrait::Possible;
                if (nothrow)
                    asked = ConstructionTrait::Nothrow;
                VTRY(r, constructible_types(n, m.type, {}, asked, one));
                if (!one)
                    rest = false;
                continue;
            }
            if (kind == Type::Kind::ClassType || kind == Type::Kind::Array ||
                (m.details().default_initializer && nothrow))
                return not_supported_because(
                    n, "dcl.init.aggr",
                    "a constructibility trait: aggregate member left to "
                    "value-initialization");
            continue;
        }
        /* [dcl.init]/17.5: an array is not initialized by an expression
           (a declval is no string literal), and a parenthesized list
           elides no braces ([dcl.init]/17.6.2.2) */
        if (type_table[m.type.unqualified()].kind == Type::Kind::Array) {
            const struct Type &from =
                type_table[arguments[i].type.unqualified()];
            if (from.kind != Type::Kind::ClassType ||
                !has_conversion_functions(from.entity))
                return AnalysisResult::WellFormed;
            /* the argument's class has conversion functions: an object is
               made where one gives a c, which the implicit copy
               constructor's const c & binds */
            QualifiedType parameter = QualifiedType::make(
                type_table.lvalue_reference_to(
                    QualifiedType::make(x.type.unqualified(), cv_const)),
                cv_none);
            InitializedValue converted;
            bool made_one = false;
            VTRY(r, try_initialization(n, arguments[i], parameter,
                                       InitForm::Direct, converted, made_one));
            if (made_one && nothrow)
                return not_supported_because(
                    n, "dcl.init.aggr",
                    "a constructibility trait: whether an aggregate from a "
                    "conversion function throws");
            value = made_one && arguments.size() == 1;
            return AnalysisResult::WellFormed;
        }
        InitializedValue made;
        bool ok = false;
        VTRY(r, try_initialization(n, arguments[i], m.type, InitForm::Copy,
                                   made, ok));
        if (!ok)
            return AnalysisResult::WellFormed;
        nodes.append(made.node);
    }
    value = rest;
    if (!value || !nothrow)
        return AnalysisResult::WellFormed;
    for (SemanticIndex node : nodes) {
        bool throwing = false;
        VTRY(r, potentially_throwing(n, node, throwing));
        if (throwing)
            value = false;
    }
    return AnalysisResult::WellFormed;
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
    EntityIndex c = 0;
    if (is_class) {
        c = k.entity;
        /* [meta.unary.prop]/1: a member class deferred while an argument
           of its specialization is being defined (CRTP: llvm's
           PostOrderTraversalBase<D>::StackEntry in a SmallVector) is
           defined here */
        complete_for_trait(c);
        /* [temp.inst]/2: one that waits for the class being defined is
           required complete here (libc++'s allocator of a container's
           element) */
        uint32_t record = entity_table[c].instantiation.number();
        if (record && !entity_table[c].defined &&
            !entity_table[c].details().size &&
            !instantiations[InstantiationRef::from_number(record)].defining &&
            instantiations[InstantiationRef::from_number(record)]
                    .specialization == c) {
            EntityIndex done = c;
            VTRY(defined, define_class_outside(n, record - 1, done));
        }
        if (!entity_table[c].details().size)
            return not_supported_because(
                n, "dcl.init",
                "a constructibility trait of a class that has no size");
        bool throws = false;
        if (!class_destructible(c, throws))
            return AnalysisResult::WellFormed;
        /* [impl.clang] the variable's destruction counts too */
        if ((throws && nothrow) ||
            (asked == ConstructionTrait::Trivial && destroys(c)))
            return AnalysisResult::WellFormed;
        /* [class.mem]/6: a default member initializer is a complete-class
           context of the outermost enclosing class: while that class is
           being defined, the nested class cannot be default-constructed
           (clang: it is not constructible yet) */
        if (!count && default_initializer_pending(c))
            return AnalysisResult::WellFormed;
        bool one_of_its_own =
            count == 1 && same_or_derived_class(arguments[0], c);
        if (is_aggregate(c) && count && !one_of_its_own) {
            /* [dcl.init]/17.6.2.2: an aggregate is initialized from a
               parenthesized list since C++20 only (P0960R3); before it,
               no object is made, unless a conversion function of the
               argument's class gives one */
            bool converting =
                count == 1 &&
                type_table[arguments[0].type.unqualified()].kind ==
                    Type::Kind::ClassType &&
                has_conversion_functions(
                    type_table[arguments[0].type.unqualified()].entity);
            if (tokens.files.behavior.edition < StandardEdition::Cplusplus20 &&
                !converting)
                return AnalysisResult::WellFormed;
            VTRY(listed, aggregate_paren_initialization(n, c, arguments,
                                                        nothrow, value));
            value = value && asked != ConstructionTrait::Trivial;
            return listed;
        }
        /* no constructor takes these: no object is made, unless a
           conversion function of the argument's class gives one */
        /* (a constructor template is a constructor too: pair<const G, int>
           whose defaulted copy and move are deleted keeps its converting
           templates) */
        if (!entity_table[c].details().first_constructor &&
            !entity_table[c].details().constructor_templates && count &&
            !one_of_its_own) {
            if (count == 1 &&
                type_table[arguments[0].type.unqualified()].kind ==
                    Type::Kind::ClassType &&
                has_conversion_functions(
                    type_table[arguments[0].type.unqualified()].entity))
                return not_supported_because(
                    n, "over.match.copy",
                    "a constructibility trait: argument class with conversion "
                    "functions");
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
        SubstitutionMark mark = mark_substitution();
        substituting++;
        unevaluated++;
        r = class_direct_initialization(n, c, arguments, m);
        unevaluated--;
        substituting--;
        if (r == AnalysisResult::IllFormed && undo_substitution(mark))
            return AnalysisResult::WellFormed;
        ok = r == AnalysisResult::WellFormed;
    } else {
        r = try_initialization(n, arguments[0], t, InitForm::Direct, made, ok);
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
