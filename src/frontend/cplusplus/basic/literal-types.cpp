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
#include "../cplusplus-internal.h"
#include "frontend/cplusplus/sema.h"

namespace cplusplus
{

namespace
{

/* the worse of two answers for a type made of both: not literal, then
   unknown */
constness both(constness a, constness b)
{
    if (a == constness::not_constant || b == constness::not_constant)
        return constness::not_constant;
    if (a == constness::unknown || b == constness::unknown)
        return constness::unknown;
    return constness::constant;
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
constness semantic_analysis::literal_type(qualified_type t) const
{
    const struct type &record = type_table[t.unqualified()];
    switch (record.kind) {
    case type_kind::array:
        return literal_type(record.operand);
    case type_kind::class_type:
        return literal_class(record.entity);
    default:
        /* void, the scalar types ([basic.types]/9: arithmetic,
           enumeration, pointer, pointer-to-member, std::nullptr_t) and
           the references */
        return constness::constant;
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
constness semantic_analysis::implicit_default_constexpr(entity_index c) const
{
    require_complete(c);
    const entity &x = entity_table[c];
    if (!x.defined)
        return constness::unknown;
    if (x.details().virtual_base_count)
        return constness::not_constant;
    bool uninitialized_allowed =
        tokens.files.behavior.has(language_feature::constexpr_destructors);
    constness result = constness::constant;
    auto subobject_class = [&](entity_index k) {
        if (is_aggregate(k)) {
            /* an aggregate's default initialization: as its implicit
               constructor would do */
            return implicit_default_constexpr(k);
        }
        const entity &y = entity_table[k];
        if (y.details().constructor_templates)
            return constness::unknown;
        bool declared = false;
        for (entity_index f = y.details().first_constructor; f;
             f = entity_table[f].details().next_constructor) {
            if (entity_table[f].implicit)
                continue;
            declared = true;
            if (!type_table[entity_table[f].type.unqualified()]
                     .parameter_count) {
                if (entity_table[f].constexpr_)
                    return constness::constant;
                return constness::not_constant;
            }
        }
        if (declared)
            /* none without parameters (one with default arguments is not
               followed) */
            return constness::unknown;
        return implicit_default_constexpr(k);
    };
    for (uint32_t i = 0; i < x.details().base_count; i++) {
        qualified_type b =
            entity_table[class_bases[x.details().first_base + i]].type;
        const struct type &bk = type_table[b.unqualified()];
        if (bk.kind != type_kind::class_type)
            return constness::unknown;
        result = both(result, subobject_class(bk.entity));
    }
    bool union_initialized = false;
    for (uint32_t i = 0; i < x.member_count; i++) {
        const entity &m = entity_table[class_members[x.first_member + i]];
        if (m.kind != entity_kind::variable || !m.nonstatic_member ||
            m.base_subobject)
            continue;
        if (m.details().default_initializer) {
            union_initialized = true;
            continue;
        }
        qualified_type t = m.type;
        while (type_table[t.unqualified()].kind == type_kind::array)
            t = type_table[t.unqualified()].operand;
        const struct type &mk = type_table[t.unqualified()];
        if (mk.kind == type_kind::class_type) {
            constness k = subobject_class(mk.entity);
            if (x.union_) {
                if (k == constness::constant)
                    union_initialized = true;
                continue;
            }
            result = both(result, k);
        } else if (!x.union_ && !uninitialized_allowed) {
            result = constness::not_constant;
        }
    }
    if (x.union_ && x.member_count && !union_initialized &&
        !uninitialized_allowed)
        result = constness::not_constant;
    return result;
}

constness semantic_analysis::literal_class(entity_index c) const
{
    require_complete(c);
    const entity &x = entity_table[c];
    if (!x.defined)
        return constness::unknown;
    /* "it has a constexpr destructor": before C++20 a trivial one
       ([dcl.constexpr]/3, C++17's [basic.types]/10.5.1); one with a body
       is constexpr only if declared so ([dcl.constexpr]/1) */
    constness result = constness::constant;
    if (x.details().destructor &&
        !entity_table[x.details().destructor].implicit) {
        const entity &d = entity_table[x.details().destructor];
        bool provided = d.definition && semantics[d.definition].kind ==
                                            semantic_kind::function_body;
        if (provided && !d.constexpr_)
            return constness::not_constant;
        if (!provided ||
            !tokens.files.behavior.has(language_feature::constexpr_destructors))
            result = constness::unknown;
    }
    /* "an aggregate type, or has at least one constexpr constructor ...
       that is not a copy or move constructor" */
    if (!is_aggregate(c)) {
        /* the implicitly declared ones: constexpr when they would satisfy
           a constexpr constructor's requirements ([class.default.ctor]/4,
           [class.copy.ctor]/12), which analysis does not check */
        constness constructor = constness::unknown;
        for (entity_index k = x.details().first_constructor; k;
             k = entity_table[k].details().next_constructor)
            if (!entity_table[k].implicit)
                constructor = constness::not_constant;
        for (entity_index k = x.details().first_constructor; k;
             k = entity_table[k].details().next_constructor)
            if (entity_table[k].constexpr_ && !copy_or_move_constructor(c, k))
                constructor = constness::constant;
        /* no constructor declared: the implicit default constructor,
           constexpr when it would satisfy a constexpr constructor's
           requirements ([class.default.ctor]/4) */
        bool declared =
            x.details().constructor_templates || x.inherits_constructors;
        for (entity_index k = x.details().first_constructor; k;
             k = entity_table[k].details().next_constructor)
            if (!entity_table[k].implicit)
                declared = true;
        if (!declared && constructor != constness::constant) {
            /* [impl.clang] a trivial default constructor makes the class
               literal too (clang's isLiteral: hasTrivialDefaultConstructor,
               whose X() leaves members uninitialized before C++20) */
            bool known = true;
            if (trivial_default_constructor(c, known) && known)
                constructor = constness::constant;
            else if (known)
                constructor = implicit_default_constexpr(c);
        }
        /* an implicit constructor that is no copy or move one (the
           defaulted default constructor beside user-provided ones) is
           constexpr when it would satisfy [dcl.constexpr]'s rules, which
           analysis does not check: not decided */
        for (entity_index k = x.details().first_constructor; k;
             k = entity_table[k].details().next_constructor)
            if (declared && entity_table[k].implicit &&
                !copy_or_move_constructor(c, k) &&
                constructor == constness::not_constant)
                constructor = constness::unknown;
        /* "or constructor template", never a copy or move one: one not
           declared constexpr here is not decided */
        if (x.details().constructor_templates &&
            constructor != constness::constant) {
            constructor = constness::unknown;
            /* the templates of that name, through the index of them by
               name (a scan of every template made this most of V8's
               analysis) */
            const record_chains &chains = held_templates();
            for (uint32_t i = chains.first(x.details().constructor_templates);
                 i; i = chains.after(i)) {
                const function_template &f =
                    function_templates[template_ref::from_number(i)];
                if (entity_table[f.entity].constexpr_)
                    constructor = constness::constant;
            }
        }
        result = both(result, constructor);
    }
    /* the subobjects: each non-volatile and literal, or for a union one
       of them */
    /* (a union without members is literal for clang, which the rule's
       "at least one" does not say) */
    constness members = constness::constant;
    /* before C++20 the destructor must be trivial: a union with a variant
       member of a class with a non-trivial one has it deleted, and is
       not literal (clang's __is_literal, llvm-project issue 85550) */
    if (x.union_ &&
        !tokens.files.behavior.has(language_feature::constexpr_destructors)) {
        for (uint32_t i = 0; i < x.member_count; i++) {
            qualified_type m =
                entity_table[class_members[x.first_member + i]].type;
            while (type_table[m.unqualified()].kind == type_kind::array)
                m = type_table[m.unqualified()].operand;
            const struct type &mk = type_table[m.unqualified()];
            if (mk.kind == type_kind::class_type && destroys(mk.entity))
                return constness::not_constant;
        }
    }
    if (x.union_ && x.member_count)
        members = constness::not_constant;
    for (uint32_t i = 0; i < x.member_count; i++) {
        qualified_type m = entity_table[class_members[x.first_member + i]].type;
        constness literal = constness::not_constant;
        if (!(m.cv() & cv_volatile))
            literal = literal_type(m);
        if (!x.union_)
            members = both(members, literal);
        else if (literal == constness::constant)
            members = constness::constant;
        else if (literal == constness::unknown &&
                 members == constness::not_constant)
            members = constness::unknown;
    }
    for (uint32_t i = 0; i < x.details().base_count; i++)
        members = both(
            members,
            literal_type(
                entity_table[class_bases[x.details().first_base + i]].type));
    return both(result, members);
}

} // namespace cplusplus
