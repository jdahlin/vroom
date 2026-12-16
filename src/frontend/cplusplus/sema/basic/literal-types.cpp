/*
 * literal-types.cpp: [basic.types]/10's literal types, which
 * [dcl.constexpr]/3 asks of a constexpr function's parameters, its return
 * type and the variables its body defines (until C++23).
 *
 * The test answers constant for a literal type, not_constant for one that
 * is not, and unknown where analysis does not know enough of a class: an
 * implicitly declared default constructor or a defaulted destructor
 * (whether either is constexpr), an incomplete class.  Only not_constant
 * makes a program ill-formed.
 */
#include "../../cplusplus-internal.h"
#include "frontend/cplusplus/sema.h"

namespace cplusplus
{

namespace
{

/* the worse of two answers for a type made of both: not literal, then
   unknown */
Constness both(Constness a, Constness b)
{
    if (a == Constness::NotConstant || b == Constness::NotConstant)
        return Constness::NotConstant;
    if (a == Constness::Unknown || b == Constness::Unknown)
        return Constness::Unknown;
    return Constness::Constant;
}

} // namespace

/*
 * [basic.types]/10: "A type is a literal type if it is: cv void;
 * or a scalar type; or a reference type; or an array of literal type; or a
 * possibly cv-qualified class type that has all of the following
 * properties: it has a constexpr destructor, it is either a closure type,
 * an aggregate type, or has at least one constexpr constructor or
 * constructor template (possibly inherited from a base class) that is not
 * a copy or move constructor, if it is a union, at least one of its
 * non-static data members is of non-volatile literal type, and if it is
 * not a union, all of its non-static data members and base classes are of
 * non-volatile literal types."
 */
Constness SemanticAnalysis::literal_type(QualifiedType t) const
{
    const struct Type &record = type_table[t.unqualified()];
    switch (record.kind) {
    case Type::Kind::Array:
        return literal_type(record.operand);
    case Type::Kind::ClassType:
        return literal_class(record.entity);
    default:
        /* void, the scalar types ([basic.types]/9: arithmetic,
           enumeration, pointer, pointer-to-member, std::nullptr_t) and
           the references */
        return Constness::Constant;
    }
}

/*
 * [class.default.ctor]/4: the implicit default constructor of c is
 * constexpr when the user-written X() {} would satisfy
 * [dcl.constexpr]/3's requirements: no virtual base ([dcl.constexpr]/3.2
 * before C++23); each base and each member of class type (and array of
 * one) without a default member initializer default-constructed by a
 * constexpr constructor; before C++20 ([dcl.constexpr]/4.3 of C++17) every
 * other non-static data member initialized by its default member
 * initializer (a union, one of them).  Clang's
 * defaultedDefaultConstructorIsConstexpr.  unknown where the constructor
 * a subobject's default construction chooses is not plain
 */
Constness SemanticAnalysis::implicit_default_constexpr(EntityIndex c) const
{
    require_complete(c);
    const Entity &x = entity_table[c];
    if (!x.defined)
        return Constness::Unknown;
    if (x.details().virtual_base_count)
        return Constness::NotConstant;
    bool uninitialized_allowed =
        tokens.files.behavior.has(LanguageFeature::ConstexprDestructors);
    Constness result = Constness::Constant;
    auto subobject_class = [&](EntityIndex k) {
        if (is_aggregate(k)) {
            /* an aggregate's default initialization: as its implicit
               constructor would do */
            return implicit_default_constexpr(k);
        }
        const Entity &y = entity_table[k];
        if (y.details().constructor_templates)
            return Constness::Unknown;
        bool declared = false;
        for (EntityIndex f : constructors_of(y)) {
            if (entity_table[f].implicit)
                continue;
            declared = true;
            if (!type_table[entity_table[f].type.unqualified()]
                     .parameter_count) {
                if (entity_table[f].constexpr_)
                    return Constness::Constant;
                return Constness::NotConstant;
            }
        }
        if (declared)
            /* none without parameters (one with default arguments is not
               followed) */
            return Constness::Unknown;
        return implicit_default_constexpr(k);
    };
    for (EntityIndex base : bases_of(x)) {
        QualifiedType b = entity_table[base].type;
        const struct Type &bk = type_table[b.unqualified()];
        if (bk.kind != Type::Kind::ClassType)
            return Constness::Unknown;
        result = both(result, subobject_class(bk.entity));
    }
    bool union_initialized = false;
    for (EntityIndex member : members_of(x)) {
        const Entity &m = entity_table[member];
        if (m.kind != Entity::Kind::Variable || !m.nonstatic_member ||
            m.base_subobject)
            continue;
        if (m.details().default_initializer) {
            union_initialized = true;
            continue;
        }
        QualifiedType t = m.type;
        while (type_table[t.unqualified()].kind == Type::Kind::Array)
            t = type_table[t.unqualified()].operand;
        const struct Type &mk = type_table[t.unqualified()];
        if (mk.kind == Type::Kind::ClassType) {
            Constness k = subobject_class(mk.entity);
            if (x.union_) {
                if (k == Constness::Constant)
                    union_initialized = true;
                continue;
            }
            result = both(result, k);
        } else if (!x.union_ && !uninitialized_allowed) {
            result = Constness::NotConstant;
        }
    }
    if (x.union_ && x.member_count && !union_initialized &&
        !uninitialized_allowed)
        result = Constness::NotConstant;
    return result;
}

Constness SemanticAnalysis::literal_class(EntityIndex c) const
{
    require_complete(c);
    const Entity &x = entity_table[c];
    if (!x.defined)
        return Constness::Unknown;
    /* "it has a constexpr destructor": before C++20 a trivial one
       ([dcl.constexpr]/3, C++17's [basic.types]/10.5.1); one with a body
       is constexpr only if declared so ([dcl.constexpr]/1) */
    Constness result = Constness::Constant;
    if (x.details().destructor &&
        !entity_table[x.details().destructor].implicit) {
        const Entity &d = entity_table[x.details().destructor];
        bool provided = d.definition && semantics[d.definition].kind ==
                                            SemanticNode::Kind::FunctionBody;
        if (provided && !d.constexpr_)
            return Constness::NotConstant;
        if (!provided ||
            !tokens.files.behavior.has(LanguageFeature::ConstexprDestructors))
            result = Constness::Unknown;
    }
    /* "an aggregate type, or has at least one constexpr constructor ...
       that is not a copy or move constructor" */
    if (!is_aggregate(c)) {
        /* the implicitly declared ones: constexpr when they would satisfy
           a constexpr constructor's requirements ([class.default.ctor]/4,
           [class.copy.ctor]/12), which analysis does not check */
        Constness constructor = Constness::Unknown;
        for (EntityIndex k : constructors_of(x))
            if (!entity_table[k].implicit)
                constructor = Constness::NotConstant;
        for (EntityIndex k : constructors_of(x))
            if (entity_table[k].constexpr_ && !copy_or_move_constructor(c, k))
                constructor = Constness::Constant;
        /* no constructor declared: the implicit default constructor,
           constexpr when it would satisfy a constexpr constructor's
           requirements ([class.default.ctor]/4) */
        bool declared =
            x.details().constructor_templates || x.inherits_constructors;
        for (EntityIndex k : constructors_of(x))
            if (!entity_table[k].implicit)
                declared = true;
        if (!declared && constructor != Constness::Constant) {
            /* [impl.clang] a trivial default constructor makes the class
               literal too (clang's isLiteral: hasTrivialDefaultConstructor,
               whose X() leaves members uninitialized before C++20) */
            bool known = true;
            if (trivial_default_constructor(c, known) && known)
                constructor = Constness::Constant;
            else if (known)
                constructor = implicit_default_constexpr(c);
        }
        /* an implicit constructor that is no copy or move one (the
           defaulted default constructor beside user-provided ones) is
           constexpr when it would satisfy [dcl.constexpr]'s rules, which
           analysis does not check: not decided */
        for (EntityIndex k : constructors_of(x))
            if (declared && entity_table[k].implicit &&
                !copy_or_move_constructor(c, k) &&
                constructor == Constness::NotConstant)
                constructor = Constness::Unknown;
        /* "or constructor template", never a copy or move one: one not
           declared constexpr here is not decided */
        if (x.details().constructor_templates &&
            constructor != Constness::Constant) {
            constructor = Constness::Unknown;
            /* the templates of that name, through the index of them by
               name (a scan of every template made this most of V8's
               analysis) */
            const RecordChains &chains = held_templates();
            for (uint32_t i = chains.first(x.details().constructor_templates);
                 i; i = chains.after(i)) {
                const FunctionTemplate &f =
                    function_templates[TemplateRef::from_number(i)];
                if (entity_table[f.entity].constexpr_)
                    constructor = Constness::Constant;
            }
        }
        result = both(result, constructor);
    }
    /* the subobjects: each non-volatile and literal, or for a union one
       of them */
    /* (a union without members is literal for clang, which the rule's
       "at least one" does not say) */
    Constness members = Constness::Constant;
    /* before C++20 the destructor must be trivial: a union with a variant
       member of a class with a non-trivial one has it deleted, and is
       not literal (clang's __is_literal, llvm-project issue 85550) */
    if (x.union_ &&
        !tokens.files.behavior.has(LanguageFeature::ConstexprDestructors)) {
        for (EntityIndex member_index : members_of(x)) {
            QualifiedType m = entity_table[member_index].type;
            while (type_table[m.unqualified()].kind == Type::Kind::Array)
                m = type_table[m.unqualified()].operand;
            const struct Type &mk = type_table[m.unqualified()];
            if (mk.kind == Type::Kind::ClassType && destroys(mk.entity))
                return Constness::NotConstant;
        }
    }
    if (x.union_ && x.member_count)
        members = Constness::NotConstant;
    for (EntityIndex member_index : members_of(x)) {
        /* (a base is judged below: once, or a tuple of n elements, a chain
           of n bases, takes 2^n steps) */
        if (entity_table[member_index].base_subobject)
            continue;
        QualifiedType m = entity_table[member_index].type;
        Constness literal = Constness::NotConstant;
        if (!m.cv().has(cv_volatile))
            literal = literal_type(m);
        if (!x.union_)
            members = both(members, literal);
        else if (literal == Constness::Constant)
            members = Constness::Constant;
        else if (literal == Constness::Unknown &&
                 members == Constness::NotConstant)
            members = Constness::Unknown;
    }
    for (EntityIndex base : bases_of(x))
        members = both(members, literal_type(entity_table[base].type));
    return both(result, members);
}

} // namespace cplusplus
