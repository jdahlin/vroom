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

/* [class.dtor]: whether an object of class c can be destroyed (its
   destructor, and those of its subobjects when it is implicit, is neither
   deleted nor inaccessible) and, nothrow, whether that cannot throw
   ([except.spec]/8: an implicit destructor throws when a subobject's does).
   throws is set when a destructor's exception specification allows it.
   subobject: c's access was checked from the class it is a subobject of */
bool SemanticAnalysis::class_destructible(EntityIndex c, bool &throws,
                                          bool subobject)
{
    const Entity &x = entity_table[c];
    if (x.details().destructor) {
        const Entity &d = entity_table[x.details().destructor];
        if (d.deleted || (!subobject && !accessible(x.details().destructor)))
            return false;
        if (!d.implicit) {
            if (!declared_non_throwing(x.details().destructor))
                throws = true;
            return true;
        }
    }
    OwnedArray<EntityIndex> classes;
    subobject_classes(c, classes);
    for (EntityIndex k : classes)
        if (subobject_destructor_inaccessible(c, k) ||
            !class_destructible(k, throws, true))
            return false;
    return true;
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

/* whether class k's default-initialization may call a constructor template or
   one with default arguments, which subobject_constructor_throws does not
   look into */
bool SemanticAnalysis::default_through_other_form(EntityIndex k) const
{
    if (entity_table[k].details().constructor_templates)
        return true;
    for (EntityIndex e : constructors_of(k)) {
        const struct Type &f = type_table[entity_table[e].type.unqualified()];
        if (f.parameter_count &&
            f.parameter_count == entity_table[e].details().default_arguments)
            return true;
    }
    return false;
}

/* [except.spec]/8-9: whether the implicit constructor f of its class
   (default, or copy: one parameter) can throw, one of its subobjects'
   constructors it calls being potentially-throwing; known is false when a
   default member initializer or an overload would have to be analysed */
bool SemanticAnalysis::implicit_constructor_throws(EntityIndex f, bool &known)
{
    EntityIndex c = entity_table[f].enclosing;
    TypeIndex ft = entity_table[f].type.unqualified();
    bool copy = type_table[ft].parameter_count != 0;
    bool move = false;
    /* [except.spec]/8: an inheriting constructor invokes the inherited one
       and default-initializes the other subobjects */
    EntityIndex inherited = entity_table[f].details().inherited_constructor;
    EntityIndex from = 0;
    if (inherited) {
        from = entity_table[inherited].enclosing;
        if (entity_table[inherited].implicit) {
            if (implicit_constructor_throws(inherited, known))
                return true;
            if (!known)
                return false;
        } else if (!declared_non_throwing(inherited)) {
            return true;
        }
        copy = false;
    } else if (copy) {
        const struct Type &p =
            type_table[type_table.parameters(ft)[0].unqualified()];
        move = p.kind == Type::Kind::RvalueReference;
    }
    if (!copy && !entity_table[f].definition)
        analyse_postponed_body(f);
    const Entity x = entity_table[c];
    for (uint32_t i = 0; !copy && i < x.member_count; i++) {
        EntityIndex e = class_members[x.first_member + i];
        if (!entity_table[e].details().default_initializer)
            continue;
        bool throws = false;
        /* a complete class's initializer not analysed yet (its implicit
           constructor is defined on use): analysed now, for what it throws
           (<utility>'s pair<const string, J>() noexcept, asked from J's own
           member function) */
        if (!default_initializer_throws(e, throws) && entity_table[c].defined &&
            entity_table[e].details().default_initializer) {
            DiagnosticsSuppressedIf hush(diagnostics, true);
            size_t unsupported_before = unsupported.size();
            /* (what default_member_initializer does for the value: one that
               names no member needs no object) */
            QualifiedType member_type = entity_table[e].type;
            SyntaxRef init = entity_table[e].details().default_initializer;
            InitializedValue value;
            AnalysisResult analysed = AnalysisResult::WellFormed;
            if (!entity_table[e].initializer_active) {
                entity_table[e].initializer_active = true;
                {
                    ScopedValue<TokenIndex> horizon(
                        lookup_horizon, member_initializer_horizon(c));
                    ScopedValue member(initialized_member, e);
                    analysed = initializer(init, member_type, value);
                }
                entity_table[e].initializer_active = false;
                bool throwing = false;
                if (analysed == AnalysisResult::WellFormed &&
                    potentially_throwing(init, value.node, throwing) ==
                        AnalysisResult::WellFormed) {
                    auto outcome =
                        EntityDetails::InitializerException::CannotThrow;
                    if (throwing)
                        outcome = EntityDetails::InitializerException::MayThrow;
                    entity_table.set(entity_table[e],
                                     &EntityDetails::initializer_throws,
                                     outcome);
                }
            }
            unsupported.resize(unsupported_before);
        }
        if (!default_initializer_throws(e, throws)) {
            known = false;
            return false;
        }
        if (throws)
            return true;
    }
    OwnedArray<EntityIndex> classes;
    subobject_classes(c, classes);
    for (EntityIndex k : classes) {
        if (k == from || (!copy && !default_constructed(c, k)))
            continue;
        if (inherited && default_through_other_form(k)) {
            known = false;
            return false;
        }
        if (subobject_constructor_throws(k, copy, known, move))
            return true;
        if (!known)
            return false;
    }
    return false;
}

/* ... the default constructor of class k, or its copy/move constructor,
   can throw */
bool SemanticAnalysis::subobject_constructor_throws(EntityIndex k, bool copy,
                                                    bool &known, bool move)
{
    EntityIndex found = 0;
    EntityIndex found_move = 0;
    for (EntityIndex e : constructors_of(k)) {
        const struct Type &f = type_table[entity_table[e].type.unqualified()];
        if (!copy && f.parameter_count == 0)
            found = e;
        if (copy && copy_or_move_constructor(k, e)) {
            const struct Type &p = type_table
                [type_table.parameters(entity_table[e].type.unqualified())[0]
                     .unqualified()];
            if (move && p.kind == Type::Kind::RvalueReference &&
                p.operand.unqualified() == entity_table[k].type.unqualified())
                found_move = e;
            if (p.kind == Type::Kind::LvalueReference &&
                p.operand.unqualified() == entity_table[k].type.unqualified() &&
                (!found || p.operand.cv() == cv_const))
                found = e;
        }
    }
    if (found_move)
        found = found_move;
    if (found) {
        if (entity_table[found].implicit)
            return implicit_constructor_throws(found, known);
        return !declared_non_throwing(found);
    }
    /* none declared: a trivial one, which copies bytes or does nothing */
    if (copy && !copies_bytes(k))
        known = false;
    return false;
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
                VTRY(r, constructible_types(n, m.type, {}, nothrow, one));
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

/* [dcl.init]/8 of an aggregate: value-initialization, which calls
   the implicit default constructor when it is not trivial */
AnalysisResult SemanticAnalysis::aggregate_value_initialization(SyntaxRef n,
                                                                EntityIndex c,
                                                                bool nothrow,
                                                                bool &value)
{
    value = !default_constructor_deleted(c);
    if (!value || !nothrow)
        return AnalysisResult::WellFormed;
    for (EntityIndex k : constructors_of(c)) {
        if (!entity_table[k].implicit ||
            type_table[entity_table[k].type.unqualified()].parameter_count)
            continue;
        bool known = true;
        if (implicit_constructor_throws(k, known))
            value = false;
        if (!known)
            return not_supported_because(
                n, "except.spec",
                "a constructibility trait: unknown whether an implicit "
                "constructor throws");
    }
    return AnalysisResult::WellFormed;
}

/* the declaration T t(a...) and whether it can throw (nothrow), as the
   traits ask; value is set when the analysis has an answer */
AnalysisResult
SemanticAnalysis::constructible_types(SyntaxRef n, QualifiedType t,
                                      CheckedSpan<const QualifiedType> types,
                                      bool nothrow, bool &value)
{
    auto count = types.size();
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
        return constructible_types(n, k.operand, {}, nothrow, value);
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
        if (throws && nothrow)
            return AnalysisResult::WellFormed;
        /* [class.mem]/6: a default member initializer is a complete-class
           context of the outermost enclosing class: while that class is
           being defined, the nested class cannot be default-constructed
           (clang: it is not constructible yet) */
        if (!count && default_initializer_pending(c))
            return AnalysisResult::WellFormed;
        /* [dcl.init]/8.2: a trivial default constructor does nothing */
        if (!count && trivial_defaulted_default_constructor(c)) {
            value = !default_constructor_deleted(c);
            return AnalysisResult::WellFormed;
        }
        /* a volatile object is not copied by an implicit constructor */
        if (count == 1 && arguments[0].type.cv().has(cv_volatile)) {
            /* [over.ics.ref]/3: no constructor taking a reference to a
               non-volatile type binds the volatile object: with no
               constructor template, none of a volatile parameter, and no
               conversion function of the class, the class is not
               constructible from it */
            bool bindable = has_conversion_functions(c);
            if (arguments[0].type.unqualified() !=
                entity_table[c].type.unqualified())
                bindable = true;
            if (entity_table[c].details().constructor_templates)
                bindable = true;
            for (EntityIndex ctor : constructors_of(c)) {
                const struct Type &ft =
                    type_table[entity_table[ctor].type.unqualified()];
                for (uint32_t i = 0; i < ft.parameter_count; i++) {
                    QualifiedType p = type_table.parameters(
                        entity_table[ctor].type.unqualified())[i];
                    const struct Type &pt = type_table[p.unqualified()];
                    if (pt.kind == Type::Kind::LvalueReference ||
                        pt.kind == Type::Kind::RvalueReference)
                        p = pt.operand;
                    bindable = bindable || p.cv().has(cv_volatile);
                }
            }
            if (bindable)
                return not_supported_because(
                    n, "dcl.init",
                    "a constructibility trait: initialization from a "
                    "volatile object");
            value = false;
            return AnalysisResult::WellFormed;
        }
        bool one_of_its_own =
            count == 1 && same_or_derived_class(arguments[0], c);
        if (is_aggregate(c) && !one_of_its_own) {
            if (!count)
                return aggregate_value_initialization(n, c, nothrow, value);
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
            return aggregate_paren_initialization(n, c, arguments, nothrow,
                                                  value);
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
        /* (__is_constructible asks only whether the copy can be made, a
           memberwise one included: not what it throws) */
        if (!nothrow)
            constructible_trait_depth++;
        r = class_direct_initialization(n, c, arguments, m);
        if (!nothrow)
            constructible_trait_depth--;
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
    if (!nothrow)
        return AnalysisResult::WellFormed;
    SemanticIndex node = made.node;
    if (is_class)
        node = m.node;
    bool throwing = false;
    VTRY_SET(r, potentially_throwing(n, node, throwing));
    value = !throwing;
    return AnalysisResult::WellFormed;
}

/*
 * __is_trivially_constructible(T, Args...) ([meta.unary.prop]
 * is_trivially_constructible: "is_constructible_v<T, Args...> is true and
 * the variable definition for is_constructible, as defined below, is known
 * to call no operation that is not trivial ([basic.types],
 * [special])"), given that the definition is well-formed: a class is
 * trivially constructed by a trivial default constructor from nothing, by a
 * trivial copy or move constructor from one object of its own class, and
 * from nothing else; a scalar or a reference from arguments that are no
 * class objects (a conversion function is a call).  known is false when
 * analysis cannot tell.
 */
bool SemanticAnalysis::trivially_constructed(QualifiedType t,
                                             const QualifiedType *types,
                                             uint32_t count, bool &known) const
{
    const struct Type k = type_table[t.unqualified()];
    if (k.kind == Type::Kind::Array)
        return trivially_constructed(k.operand, types, count, known);
    /* [dcl.init.ref]/5: a reference to a class object bound directly to
       an object of that class calls nothing (Z & from Z &, Z && from Z &&) */
    if ((k.kind == Type::Kind::LvalueReference ||
         k.kind == Type::Kind::RvalueReference) &&
        count == 1) {
        QualifiedType referent = k.operand;
        QualifiedType object = types[0];
        Type::Kind object_kind = type_table[object.unqualified()].kind;
        if (object_kind == Type::Kind::LvalueReference ||
            object_kind == Type::Kind::RvalueReference)
            object = type_table[object.unqualified()].operand;
        const struct Type &r = type_table[referent.unqualified()];
        const struct Type &a = type_table[object.unqualified()];
        if (r.kind == Type::Kind::ClassType &&
            a.kind == Type::Kind::ClassType && a.entity == r.entity)
            return true;
    }
    if (k.kind == Type::Kind::ClassType) {
        if (count == 0)
            return trivial_default_constructor(k.entity, known);
        /* (the argument's type: a reference to the object) */
        QualifiedType object = types[0];
        Type::Kind object_kind = type_table[object.unqualified()].kind;
        if (object_kind == Type::Kind::LvalueReference ||
            object_kind == Type::Kind::RvalueReference)
            object = type_table[object.unqualified()].operand;
        const struct Type a = type_table[object.unqualified()];
        if (count == 1 && a.kind == Type::Kind::ClassType &&
            a.entity == k.entity) {
            /* the argument: an lvalue for T&, an rvalue otherwise */
            bool rvalue = object_kind != Type::Kind::LvalueReference;
            /* [dcl.fct.def.default]/2: X(X&) = default, trivial, is no
               entity: only a non-const lvalue binds to its parameter */
            if (entity_table[k.entity].defaulted_nonconst_copy_constructor &&
                !entity_table[k.entity].defaulted_copy_constructor &&
                !entity_table[k.entity].defaulted_move_constructor)
                return !rvalue && !object.cv().has(cv_const);
            bool trivial = trivial_copy_selected(
                k.entity, rvalue, object.cv().has(cv_const), known);
            if (known)
                return trivial;
            known = true;
            return trivial_copy_constructor(k.entity);
        }
        return false;
    }
    for (const auto &entry : common::vspan(types, count)) {
        QualifiedType argument = entry;
        Type::Kind argument_kind = type_table[argument.unqualified()].kind;
        if (argument_kind == Type::Kind::LvalueReference ||
            argument_kind == Type::Kind::RvalueReference)
            argument = type_table[argument.unqualified()].operand;
        if (type_table[argument.unqualified()].kind == Type::Kind::ClassType)
            return false;
    }
    return true;
}

/* ( type-id ..._opt , ... ): __is_constructible(T, Args...) and
   __is_nothrow_constructible(T, Args...) */
AnalysisResult SemanticAnalysis::clang_constructible_trait(SyntaxRef n,
                                                           bool nothrow,
                                                           bool trivial,
                                                           ExpressionMeaning &m)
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
                    nothrow, value));
    if (value && trivial) {
        bool known = true;
        value = trivially_constructed(types[0], types.data() + 1,
                                      (types.size() - 1), known);
        if (!known)
            return not_supported_because(
                n, "class.default.ctor",
                "a trivial-constructibility trait whose triviality is unknown");
    }
    m = integer_constant(FundamentalType::Bool, value, n.first_token());
    return AnalysisResult::WellFormed;
}

} // namespace cplusplus
