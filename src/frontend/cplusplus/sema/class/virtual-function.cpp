/*
 * virtual-function.cpp: [class.virtual] virtual functions and [class.abstract]
 * abstract classes (doc/PLAN-cxx-sema.md R6).
 *
 * A member function is virtual when declared so or when it overrides a
 * virtual function of a base ([class.virtual]/1, /2); at the class's
 * closing } its virtual table is made ([abi:vtable-components]): the
 * primary base's slots, each replaced by the class's overrider, then the
 * class's new virtual functions in declaration order, then a secondary
 * table per other dynamic base ([abi:vtable-general]), whose slots the
 * class overrides call through non-virtual thunks.  An overrider with a
 * covariant return whose class has the overridden function's at a nonzero
 * offset gets a new slot, the old one a return-adjusting thunk.  What is
 * analysed: no
 * virtual bases ([class.mi]), the primary base the first base;
 * no covariant returns through virtual bases;
 * virtual destructors in the primary virtual table only (two slots, the
 * complete object and the deleting destructor, [abi:vtable-components]),
 * not pure ones; no virtual operator functions, no virtual functions in
 * unions.
 */
#include "common/attributes.h"
#include "../../cplusplus-internal.h"
#include "frontend/cplusplus/sema.h"
#include "frontend/cplusplus/sema/class.h"

namespace cplusplus
{

/* (CWG2553, C++23) whether explicit object member function e has the
   name and the parameters but the object's of virtual function g */
VNOINLINE bool
SemanticAnalysis::overrides_but_for_object(sema::Function e,
                                           sema::Function g) const
{
    const Entity &gx = entity_table[g];
    const struct Type &gt = type_table[gx.type.unqualified()];
    const sema::FunctionType et = signature(e);
    bool same = gx.name == e.name() &&
                gx.special == Entity::SpecialMember::None &&
                gt.parameter_count + 1 == et.parameter_count() &&
                gt.variadic == et.variadic();
    for (uint32_t p = 0; same && p < gt.parameter_count; p++)
        same = type_table.parameters(gx.type.unqualified())[p] ==
               signature(e).parameters()[p + 1];
    return same;
}

/* [class.virtual]/2: whether member function e has the name,
   parameter-type-list and cv-qualification of virtual function g */
bool SemanticAnalysis::overrides_function(sema::Function e,
                                          sema::Function g) const
{
    const Entity &gx = entity_table[g];
    /* [class.virtual]/7: "Even though destructors are not inherited, a
       destructor in a derived class overrides a base class destructor
       declared virtual" */
    if (gx.special == Entity::SpecialMember::Destructor ||
        entity_table[e].special == Entity::SpecialMember::Destructor)
        return gx.special == entity_table[e].special;
    /* [class.conv.fct]/1: conversion functions to different types are
       different functions, though vcc gives them one name */
    if (gx.conversion_function != entity_table[e].conversion_function)
        return false;
    if (gx.conversion_function &&
        type_table[gx.type.unqualified()].operand != signature(e).result())
        return false;
    return gx.name == e.name() && gx.same_qualifiers(entity_table[e]) &&
           same_parameters(type_table, gx.type.unqualified(),
                           e.type().unqualified());
}

/*
 * [class.copy.assign]/12: whether the virtual operator= e of class c takes
 * a class that is neither c nor one of its bases, which a class derived
 * from both could make the parameter of its implicit assignment operator.
 */
bool SemanticAnalysis::virtual_assignment_may_be_overridden_implicitly(
    sema::Class c, sema::Function e) const
{
    CheckedSpan<const QualifiedType> p = signature(e).parameters();
    Optional<sema::Class> cls = c.if_declared();
    if (!cls)
        return false;
    bool unrelated = false;
    for (QualifiedType parameter : p) {
        Optional<sema::Class> of = as_class(referenced_type(parameter));
        unrelated =
            of && of.value() != cls.value() && !cls->derives_from(of.value());
        if (unrelated)
            break;
    }
    return unrelated;
}

/* [class.virtual]/8: whether a direct base step is accessible where the
   overrider is declared: public, or its derived class declares it or is
   a friend of the step's class */
bool SemanticAnalysis::base_step_accessible(sema::Field step)
{
    sema::Scope c = scope_at(step.enclosing());
    return step.access() == Access::Public || scope_of(current_class()) == c ||
           in_friend_of(c.to_class());
}

/*
 * [class.virtual]/8: "If the class type in the covariant return type of
 * D::f differs from that of B::f, the class type in the return type of
 * D::f shall be complete at the point of declaration of D::f or shall be
 * the class type D."  The return types are covariant when "both are
 * pointers to classes, both are lvalue references to classes, or both are
 * rvalue references to classes", the class in B::f's is "an unambiguous
 * and accessible direct or indirect base class of the class in D::f's",
 * and "the cv-qualification of the return type of D::f is the same or less
 * than that of B::f".  Analysed here: a base reached by non-virtual bases
 * (a path through a virtual base is not); the rest of the function type is
 * identical.
 */
bool SemanticAnalysis::covariant_override(TypeIndex base_function,
                                          TypeIndex function)
{
    const struct Type &b = type_table[base_function];
    const struct Type &d = type_table[function];
    if (b.kind != Type::Kind::Function || d.kind != Type::Kind::Function ||
        b.parameter_count != d.parameter_count)
        return false;
    const struct Type &br = type_table[b.operand.unqualified()];
    const struct Type &dr = type_table[d.operand.unqualified()];
    if (br.kind != dr.kind || (br.kind != Type::Kind::Pointer &&
                               br.kind != Type::Kind::LvalueReference &&
                               br.kind != Type::Kind::RvalueReference))
        return false;
    /* the rest of the type is the base function's */
    if (type_table.function(
            d.operand,
            {type_table.parameters(base_function).data(), b.parameter_count},
            b.variadic, b.non_throwing, b.function_cv,
            b.function_ref) != function)
        return false;
    /* (the pointers themselves equally qualified: a* g() does not
       override a* const g(), clang's "different qualifiers") */
    if (b.operand.cv() != d.operand.cv())
        return false;
    QualifiedType bc = br.operand, dc = dr.operand;
    if (dc.cv().without(bc.cv()))
        return false;
    const struct Type &bt = type_table[bc.unqualified()];
    const struct Type &dt = type_table[dc.unqualified()];
    if (bt.kind != Type::Kind::ClassType || dt.kind != Type::Kind::ClassType)
        return false;
    /* [class.virtual]/8.2, /8.3: "the class in the return type of B::f is
       the same class as the class in the return type of D::f", with the
       same or less cv-qualification: no adjustment (CWG1250: complete or
       not) */
    if (bt.entity == dt.entity)
        return true;
    /* (a class template's specialization still to instantiate is not
       analysed: its errors would be this declaration's) */
    if (!entity_table[dt.entity].details().size &&
        !entity_table[dt.entity].defined)
        return false;
    Optional<sema::Class> derived = as_class(dc), base = as_class(bc);
    OwnedArray<sema::Field> steps;
    if (!derived || !base ||
        !single_nonvirtual_path(derived.value(), base.value()) ||
        !nonvirtual_path(derived.value(), base.value(), steps))
        return false;
    bool accessible = true;
    for (sema::Field step : steps) {
        /* "unambiguous and accessible": a private or protected base is not
           analysed */
        accessible = accessible && base_step_accessible(field_of(step));
    }
    return accessible;
}

/* the class of the pointer or reference virtual function f returns, 0 for
   another return type */
Optional<sema::Class> SemanticAnalysis::returned_class(sema::Function f) const
{
    const struct Type &ft = type_table[f.type().unqualified()];
    if (ft.kind != Type::Kind::Function)
        return {};
    const struct Type &r = type_table[ft.operand.unqualified()];
    if (r.kind != Type::Kind::Pointer &&
        r.kind != Type::Kind::LvalueReference &&
        r.kind != Type::Kind::RvalueReference)
        return {};
    const struct Type &k = type_table[r.operand.unqualified()];
    if (k.kind != Type::Kind::ClassType)
        return {};
    return class_or_none(r.operand);
}

/* the offset in class c, laid out, of its base class base, reached by
   non-virtual bases */
uint64_t SemanticAnalysis::base_path_offset(sema::Class c,
                                            sema::Class base) const
{
    uint64_t at = 0;
    while (c != base) {
        sema::Field step = nonvirtual_step(c, base).value();
        at += entity_table[step].details().offset;
        c = base_class_of(step);
    }
    return at;
}

/* whether an object of class c has a subobject of class k, at any depth */
bool SemanticAnalysis::holds_subobject(sema::Class c, sema::Class k) const
{
    for (sema::Class base : c.base_classes())
        if (base == k || holds_subobject(base, k))
            return true;
    bool holds = false;
    for (sema::Field field : c.data_members()) {
        const Optional<sema::Class> of = element_class(field.type());
        holds = of && (of.value() == k || holds_subobject(of.value(), k));
        if (holds)
            break;
    }
    return holds;
}

/* A dynamic base is at offset 0 exactly when it is on the primary base
   chain ([abi:class-types] I); another one's offset is in the layout */
Optional<bool>
SemanticAnalysis::returned_at_start(Optional<sema::Class> k_class,
                                    sema::Class base, sema::Class c,
                                    Optional<sema::Field> primary_field) const
{
    Optional<sema::Class> k = k_class;
    Optional<sema::Field> primary = primary_field;
    if (k && k.value() == base)
        return true;
    if (!base.dynamic()) {
        if (k && k.value() == c) {
            /* (an empty base of a dynamic class shares its offset 0) */
            if (empty_class(base) &&
                !(primary &&
                  holds_subobject(base_class_of(primary.value()), base)))
                return true;
            return none_value;
        }
        return base_path_offset(k.value(), base) == 0;
    }
    while (!k || k.value() != base) {
        Optional<sema::Field> step = primary;
        if (!k || k.value() != c) {
            Optional<const DynamicClass &> d = dynamic_of(k.value());
            if (!d || d->primary_is_virtual)
                return false;
            step = field_or_none(d->primary_base);
        }
        if (!step || entity_table[step.value()].virtual_base)
            return false;
        k = base_class_of(step.value());
    }
    return true;
}

/*
 * A non-static member function e just declared in class c: whether it is
 * virtual ([class.virtual]/1: "if it is first declared with the keyword
 * virtual or if it overrides a virtual member function declared in a base
 * class"), with the virt-specifiers and pure-specifier its
 * member-declarator had (virt_override, virt_final, virt_pure).
 */
AnalysisResult SemanticAnalysis::virtual_member(sema::Class c, sema::Function e,
                                                SyntaxRef declaration,
                                                TokenIndex id,
                                                bool virtual_specified)
{
    bool specified =
        virtual_specified || virt_override || virt_final || virt_pure;
    /* [class.virtual]/2: overriding: the same name, parameter-type-list,
       cv-qualification and ref-qualifier as a virtual function of a base
       (any slot of a direct base's virtual table group is one, inherited
       or not, under its first declaration's name); each function
       overridden is checked below, in every base it is in */
    Optional<sema::Function> overridden;
    /* [class.virtual]/17 holds against every function overridden */
    bool overrides_deleted = false, overrides_live = false;
    for (sema::Base base_index : c.bases()) {
        const sema::Class b = base_index.cls();
        Optional<const DynamicClass &> d = dynamic_of(b);
        if (!d)
            continue;
        const VtableGroup &first = vtable_groups[d->first_group];
        const VtableGroup &last =
            vtable_groups[d->first_group + d->group_count - 1];
        for (uint32_t k = first.first_slot;
             k < last.first_slot + last.slot_count; k++) {
            sema::Function g = vtable_slots[k];
            if (entity_table[e].explicit_object) {
                /* [class.virtual]/? (CWG2553, C++23): an explicit object
                   member function with the name and the other
                   parameters of a virtual function of a base would
                   override it were it not for its object parameter:
                   ill-formed */
                bool same = overrides_but_for_object(e, function_of(g));
                if (same)
                    return ill_formed_at_token(
                        id,
                        "an explicit object parameter cannot appear in a "
                        "virtual function",
                        "class.virtual");
                continue;
            }
            if (!overrides_function(e, function_of(g)))
                continue;
            /* (the slot's class, maybe two overrides up, may be twice
               in the overrider's though the one between is once: its
               thunk would not know which) */
            Optional<sema::Class> returned = returned_class(e);
            if (returned && vtable_returns[k] &&
                base_subobjects(returned.value(),
                                declared_of(vtable_returns[k].value())) > 1)
                return not_supported_because(
                    declaration, "class.virtual",
                    "a covariant return whose class has an overridden "
                    "function's twice");
            if (function_of(g).deleted_as_declared())
                overrides_deleted = true;
            else
                overrides_live = true;
            if (overridden && overridden.value() != g &&
                entity_table[g].type != entity_table[overridden.value()].type)
                return not_supported_because(
                    declaration, "class.virtual",
                    "an override of functions of different types in several "
                    "bases");
            if (entity_table[g].final_function)
                overridden = g;
            if (!overridden)
                overridden = g;
        }
    }
    uint32_t overrides = ~0u;
    if (!overridden && !specified)
        return AnalysisResult::WellFormed;
    if ((entity_table[e].operator_function &&
         entity_table[e].details().implemented ==
             PreprocessingOpOrPunc::EqualEqual &&
         e.defaulted_as_declared()) ||
        c.is_union())
        /* a defaulted virtual operator==, which a defaulted operator<=>
           declares again ([class.compare.default]/4), [class.union]/2's "A
           union shall not have virtual functions": not analysed (a
           constexpr virtual function is an inline one, [dcl.constexpr]/1) */
        return not_supported_because(
            declaration, "class.virtual",
            "a defaulted virtual operator==, or a virtual function of a "
            "union");
    /* [over.ass]/3: an assignment operator may be virtual like any other
       member function.  A derived class D's implicit copy or move
       assignment takes a reference to D, and overrides a base's virtual
       one only if that takes D too ([class.copy.assign]/12): a virtual
       operator= whose parameter is a class other than c or one of its
       bases is not analysed */
    if (entity_table[e].operator_function &&
        entity_table[e].details().implemented == PreprocessingOpOrPunc::Equal &&
        virtual_assignment_may_be_overridden_implicitly(c, e))
        return not_supported_because(
            declaration, "class.virtual",
            "a virtual assignment operator whose parameter is a class that "
            "may derive from its own");
    if (!entity_table[e].nonstatic_member) {
        /* [class.static.mfct]/2: "A static member function shall not be
           virtual" */
        if (virtual_specified)
            return ill_formed_at_token(id,
                                       "a static member function shall not "
                                       "be virtual",
                                       "class.static.mfct");
        return not_supported_because(
            declaration, "class.virtual",
            "a function without an object parameter that would be virtual "
            "without the virtual specifier");
    }
    /* [expr.const]/5: a constexpr virtual function of a local class, whose
       calls and destructions constant evaluation does not diagnose yet */
    if (is_local_class(c) && e.constexpr_function())
        return not_supported_because(
            declaration, "class.virtual",
            "a constexpr virtual function of a local class");
    if (overridden) {
        /* [class.virtual]/8: a covariant return type's class is complete,
           so a specialization in it is instantiated here */
        if (Optional<sema::Class> covariant = returned_class(e)) {
            /* (an identical return type needs no completion) */
            Optional<sema::Class> same =
                returned_class(function_of(overridden.value()));
            bool identical =
                same && scope_of(same.value()) == scope_of(covariant.value());
            if (!identical)
                (void)require_complete(
                    entity_table[scope_of(covariant.value())].type);
        }
        const Entity &g = entity_table[overridden.value()];
        /* [class.virtual]/8: "The return type of an overriding function
           shall be either identical to the return type of the overridden
           function or covariant" */
        /* [except.spec]/8: the overrider may add noexcept, which is no
           part of the return type */
        bool stricter =
            g.type != e.type() &&
            function_pointer_convertible(
                QualifiedType::make(type_table.pointer_to(e.type()), cv_none),
                QualifiedType::make(type_table.pointer_to(g.type), cv_none));
        if (g.type != e.type() && !stricter &&
            !covariant_override(g.type.unqualified(), e.type().unqualified())) {
            const struct Type &gt = type_table[g.type.unqualified()];
            const struct Type &et = type_table[e.type().unqualified()];
            if (gt.kind == Type::Kind::Function &&
                et.kind == Type::Kind::Function && gt.operand != et.operand) {
                const struct Type &br = type_table[gt.operand.unqualified()];
                const struct Type &dr = type_table[et.operand.unqualified()];
                /* "the class type in the return type of D::f shall be
                   complete at the point of declaration of D::f or shall be
                   the class type D" */
                if (br.kind == dr.kind &&
                    (br.kind == Type::Kind::Pointer ||
                     br.kind == Type::Kind::LvalueReference ||
                     br.kind == Type::Kind::RvalueReference)) {
                    const struct Type &dc =
                        type_table[dr.operand.unqualified()];
                    const struct Type &bc =
                        type_table[br.operand.unqualified()];
                    if (dc.kind == Type::Kind::ClassType &&
                        bc.kind == Type::Kind::ClassType &&
                        dc.entity != bc.entity && dc.entity != c &&
                        !entity_table[dc.entity].defined &&
                        !entity_table[dc.entity].instantiation)
                        return ill_formed_at_token(
                            id,
                            "if the class type in the covariant return type "
                            "of D::f differs from that of B::f, the class "
                            "type in the return type of D::f shall be "
                            "complete at the point of declaration of D::f "
                            "or shall be the class type D",
                            "class.virtual");
                }
            }
            if (gt.kind == Type::Kind::Function &&
                et.kind == Type::Kind::Function) {
                /* "an unambiguous and accessible direct or indirect base
                   class": a private or protected base on the way to a
                   class of the base function's return type */
                const struct Type &bp = type_table[gt.operand.unqualified()];
                const struct Type &dp = type_table[et.operand.unqualified()];
                if (bp.kind == dp.kind && bp.kind == Type::Kind::Pointer) {
                    Optional<sema::Class> bc = as_class(bp.operand),
                                          dc = as_class(dp.operand);
                    OwnedArray<sema::Field> steps;
                    if (bc && dc && bc.value() != dc.value() &&
                        single_nonvirtual_path(dc.value(), bc.value()) &&
                        nonvirtual_path(dc.value(), bc.value(), steps)) {
                        bool accessible = true;
                        for (sema::Field step : steps)
                            accessible = accessible &&
                                         base_step_accessible(field_of(step));
                        if (!accessible)
                            return ill_formed_at_token(
                                id,
                                "the class in the return type of the "
                                "overridden function shall be an "
                                "accessible base class of the class in "
                                "the overrider's",
                                "class.virtual");
                    }
                }
            }
            Optional<sema::Class> derived = returned_class(e),
                                  base = returned_class(
                                      function_of(overridden.value()));
            if (derived && base && derived->derives_from(base.value()) &&
                !nonvirtual_subobjects(derived.value(), base.value()))
                return not_supported_because(
                    declaration, "class.virtual",
                    "a covariant return through a virtual base");
            /* [class.virtual]/8: a return type that is neither identical
               nor covariant, of known types, is an error */
            if (gt.kind == Type::Kind::Function &&
                et.kind == Type::Kind::Function &&
                !depends_on_template_parameter(g.type) &&
                !depends_on_template_parameter(e.type())) {
                const struct Type &overrider =
                    type_table[e.type().unqualified()];
                /* [impl.clang] clang reports it and keeps the override; not
                   with a pointer or reference, whose thunk has no class */
                const char *rule =
                    "the return type of an overriding function shall be "
                    "either identical to the return type of the overridden "
                    "function or covariant with the classes of the functions";
                Type::Kind to =
                    type_table[overrider.operand.unqualified()].kind;
                if (to != Type::Kind::Fundamental &&
                    to != Type::Kind::Enumeration &&
                    to != Type::Kind::ClassType)
                    return ill_formed_at_token(id, rule, "class.virtual");
                AnalysisResult checked =
                    access_error(id, rule, "class.virtual");
                if (checked != AnalysisResult::WellFormed)
                    return checked;
            } else {
                return not_supported_because(
                    declaration, "class.virtual",
                    "an override with another return type that is not an "
                    "accepted covariant return");
            }
        }
        /* [class.virtual]/4: "If a virtual function f in some class B is
           marked with the virt-specifier final and in a class D derived
           from B a function D::f overrides B::f, the program is
           ill-formed." */
        /* [except.spec]/5 of C++14: "If a virtual function has an
           exception-specification, all declarations, including the
           definition, of any function that overrides that virtual function
           in any derived class shall only allow exceptions that are allowed
           by the exception-specification of the base class virtual
           function" (C++17's /8 asks only for non-throwing) */
        int no_laxer = 1;
        if (!tokens.files.behavior.has(
                LanguageFeature::ExceptionSpecificationInType) &&
            entity_table[e].exceptions.written)
            no_laxer =
                exceptions_no_laxer(entity_table[e].exceptions, g.exceptions);
        /* ([temp.inst]/15: a specialization's member whose specification
           is not instantiated yet: what it allows is not known) */
        if (no_laxer < 0 &&
            g.exceptions.allows == ExceptionSpecification::Allowance::Unknown)
            return not_supported_because(
                declaration, "except.spec",
                "an override of a function whose exception specification is "
                "not instantiated");
        if (no_laxer == 0)
            return ill_formed_at_token(id,
                                       "an overriding function shall only "
                                       "allow exceptions allowed by the "
                                       "overridden function's "
                                       "exception-specification",
                                       "except.spec");
        if (g.final_function)
            return ill_formed_at_token(id,
                                       "a function shall not override a "
                                       "virtual function marked final",
                                       "class.virtual");
        /* [class.virtual]/17: "A function with a deleted definition shall
           not override a function that does not have a deleted
           definition.  Likewise, a function that does not have a deleted
           definition shall not override a function with a deleted
           definition."  ([impl.clang] the class is complete all the same) */
        bool own_deleted = e.deleted_as_declared();
        if (declaration.is(SyntaxKind::FunctionDefinition) &&
            declaration.function_definition().function_body().deleted())
            own_deleted = true;
        if ((own_deleted && overrides_live) ||
            (!own_deleted && overrides_deleted))
            (void)recovered_error_at(id,
                                     "a function shall not override a "
                                     "function whose definition is deleted "
                                     "unless its own is, nor the reverse",
                                     "class.virtual");
    } else if (virt_override) {
        /* [class.virtual]/5: "If a virtual function is marked with the
           virt-specifier override and does not override a member function
           of a base class, the program is ill-formed." */
        return ill_formed_at_token(id,
                                   "a virtual function marked override "
                                   "shall override a member function of a "
                                   "base class",
                                   "class.virtual");
    } else if (!virtual_specified) {
        /* [class.mem]/14: "A virt-specifier-seq shall appear only in the
           first declaration of a virtual member function"; /12: "A
           pure-specifier shall be used only in the declaration of a
           virtual function" */
        return ill_formed_at_token(id,
                                   "a virt-specifier-seq or pure-specifier "
                                   "shall be used only in the declaration "
                                   "of a virtual function",
                                   "class.mem");
    }
    if (e.deleted())
        return not_supported_because(
            declaration, "class.virtual",
            "a deleted virtual function that overrides nothing");
    entity_table[e].virtual_ = true;
    entity_table[e].pure = virt_pure;
    entity_table[e].final_function = virt_final;
    DeclaredVirtual v;
    v.c = c;
    v.f = e;
    v.overrides = overrides;
    v.declaration = declaration;
    declared_virtuals.append(v);
    return AnalysisResult::WellFormed;
}

/*
 * [class.virtual]/2, /9 (a final overrider is unique): slot k of the
 * virtual table bg of virtual base v in class c, taken from c's direct
 * bases' groups for v (other than v itself); v's own function if none
 * overrides it, ambiguous when two bases have different overriders.
 */
sema::Function SemanticAnalysis::virtual_base_overrider(sema::Class c,
                                                        sema::Class v,
                                                        const VtableGroup &bg,
                                                        uint32_t k,
                                                        bool &ambiguous) const
{
    sema::Function own = vtable_slots[bg.first_slot + k];
    sema::Function found = own;
    for (sema::Class b : c.base_classes()) {
        Optional<const DynamicClass &> bd = dynamic_of(b);
        if (b == v || !bd)
            continue;
        for (const VtableGroup &h :
             vtable_groups.run(bd->first_group, bd->group_count)) {
            if (h.in_virtual_base != Optional<sema::Class>(v) ||
                h.offset_in_virtual != bg.offset ||
                h.subobject_class != bg.subobject_class)
                continue;
            sema::Function f = vtable_slots[h.first_slot + k];
            if (f == own || f == found)
                continue;
            if (found != own)
                ambiguous = true;
            found = f;
        }
    }
    return found;
}

/* [abi:class-types] I: the primary base, "the first non-virtual dynamic
   base class" (its subobject), 0 if none */
Optional<sema::Field> SemanticAnalysis::primary_base_choice(sema::Class c) const
{
    for (sema::Base specifier : c.bases()) {
        if (entity_table[specifier].virtual_base)
            continue;
        Optional<sema::Class> base = base_class_of(specifier).if_declared();
        if (base && base->dynamic())
            return field_of(specifier);
    }
    return {};
}

bool SemanticAnalysis::primary_chain_has(sema::Class k, sema::Class v) const
{
    Optional<sema::Class> at = k;
    while (at) {
        Optional<const DynamicClass &> d = dynamic_of(class_of(at->index()));
        if (!d || !d->primary_base)
            return false;
        at = base_class_of(d->primary_base).if_declared();
        if (d->primary_is_virtual && at && at.value() == v)
            return true;
    }
    return false;
}

/*
 * At the closing } of class c (before its layout): [class.virtual]/1 "A
 * class that declares or inherits a virtual function is called a
 * polymorphic class"; its virtual table ([abi:vtable-components]) is its
 * primary base's ([abi:class-types] I: "If C has a dynamic base class,
 * attempt to choose a primary base class B" -- the first non-virtual
 * dynamic base) with the slots the class overrides replaced, then a slot
 * per new virtual function in declaration order.  [class.abstract]/4: "A
 * class is abstract if it contains or inherits at least one pure virtual
 * function for which the final overrider is pure virtual."
 * [abi:vague-vtable]: the key function is "the first non-pure virtual
 * function that is not inline at the point of class definition".
 */
AnalysisResult SemanticAnalysis::dynamic_class_record(sema::Class c,
                                                      SyntaxRef n)
{
    /* (reads through the const table: a non-const access to a prefix's
       entity copies its record into the unit's overlay) */
    const Entities &entities = entity_table;
    /* a copy: declare_implicit below adds an entity, which may move
       entity_table's (its bases, members and type, read here, stay) */
    const Entity x = entity_table[c];
    const sema::Class cls = c;
    Optional<sema::Field> primary = primary_base_choice(cls);
    /* [abi:class-types] I: without a non-virtual dynamic base, "a nearly
       empty virtual base class" (one with nothing but its virtual table
       pointer) is the primary base, the first in inheritance graph order,
       sharing the virtual table pointer */
    OwnedArray<sema::Class> virtual_order;
    virtual_bases_in_graph_order(cls, virtual_order);
    bool primary_virtual = false;
    if (!primary) {
        /* [abi:class-types] I: the first one that is not an indirect
           primary base of another base's primary chain (C : B, B : virtual
           A makes A one), else the first */
        /* (base classes only: a member's class is no base) */
        OwnedArray<sema::Class> subobjects;
        for (sema::Class v : virtual_order)
            subobjects.append(v);
        for (sema::Class base : cls.base_classes())
            subobjects.append(base);
        Optional<sema::Class> chosen, first;
        for (sema::Class v : virtual_order) {
            if (!v.dynamic() ||
                entity_table[v.index()].details().nv_size != pointer_size())
                continue;
            if (!first)
                first = v;
            bool indirect = false;
            for (sema::Class k : subobjects)
                if (k != v && primary_chain_has(k, v))
                    indirect = true;
            if (!indirect && !chosen)
                chosen = v;
        }
        if (!chosen)
            chosen = first;
        if (chosen) {
            /* (its other groups are in its own virtual bases, nearly
               empty as it is: placed with c's virtual bases below) */
            primary = virtual_base_of(cls, chosen.value());
            primary_virtual = true;
        }
    }
    /* the virtual bases allocated with the primary base chain */
    Optional<sema::Class> primary_class;
    if (primary)
        primary_class = base_class_of(primary.value()).if_declared();
    auto allocated_with_primary = [&](sema::Class v) {
        return primary_class &&
               ((primary_virtual && primary_class.value() == v) ||
                primary_chain_has(primary_class.value(), v));
    };
    /* [abi:class-types] III: a virtual base that is the primary base of
       a non-virtual base's primary chain is allocated with that base (an
       indirect primary base): it has no virtual table of its own in c's */
    auto primary_of_nonvirtual_base = [&](sema::Class v) {
        for (sema::Base specifier : c.bases()) {
            if (specifier.is_virtual())
                continue;
            sema::Scope k = scope_at(specifier.cls());
            for (Optional<const DynamicClass &> bd =
                     dynamic_of(k.as_class().value());
                 bd && bd->primary_base;
                 bd = dynamic_of(k.as_class().value())) {
                const sema::Class next =
                    class_of(type_table[entity_table[bd->primary_base]
                                            .type.unqualified()]
                                 .entity);
                if (bd->primary_is_virtual && next == v.index())
                    return true;
                k = next;
            }
        }
        return false;
    };
    /* [abi:definitions]: a dynamic class "requires a virtual table pointer
       (because it or its bases have one or more virtual member functions
       or virtual base classes)" */
    bool any =
        primary.has_value() || entity_table[c].details().virtual_base_count;
    for (const DeclaredVirtual &v : declared_virtuals)
        if (v.c == c)
            any = true;
    if (!any)
        return AnalysisResult::WellFormed;
    /* [class.dtor]/13: "If a class has a base class with a virtual
       destructor, its destructor (whether user- or implicitly-declared)
       is virtual": the implicit one declared here, before the virtual
       table that has it ([class.dtor]/4) */
    Optional<sema::Function> written = c.destructor();
    if (!written || (entity_table[written.value()].implicit &&
                     !entity_table[written.value()].virtual_)) {
        bool virtual_destructor = false;
        for (sema::Base base_index : c.bases()) {
            const sema::Class b = base_index.cls();
            Optional<sema::Function> bd = b.destructor();
            virtual_destructor |= bd && entity_table[bd.value()].virtual_;
        }
        if (virtual_destructor) {
            Optional<sema::Function> e = written;
            if (!e)
                e = declare_implicit(c, ImplicitMember::Destructor);
            entity_table[e.value()].virtual_ = true;
            DeclaredVirtual v;
            v.c = c;
            v.f = e.value();
            v.declaration = n;
            declared_virtuals.append(v);
        }
    }
    /* [class.dtor]/6: an implicitly declared destructor is deleted when a
       subobject's destructor is deleted or inaccessible; its virtual table
       slots point at __cxa_deleted_virtual ([abi:pure-virtual]) */
    /* (C++03 has no deleted functions: the implicit destructor's
       definition destroys no element of a zero-length array) */
    OwnedArray<sema::Class> classes;
    subobject_classes(
        c, classes,
        tokens.files.behavior.has(LanguageFeature::RvalueReferences));
    for (sema::Class k : classes) {
        Optional<sema::Function> kd =
            function_or_none(entities[k].details().destructor);
        if (!(subobject_destructor_inaccessible(c, k) ||
              (kd && entities[kd.value()].deleted)))
            continue;
        Optional<sema::Function> own = c.destructor();
        /* (a user-provided destructor's subobject destructions are checked
           where it is defined, [class.dtor]/13) */
        if (own && !entity_table[own.value()].implicit &&
            !own.value().defaulted_as_declared())
            continue;
        if (own && !entity_table[own.value()].implicit)
            return not_supported_because(
                n, "class.dtor",
                "a subobject's destructor is deleted or inaccessible (the "
                "class's is defined as defaulted)");
        /* C++03 has no deleted functions: [impl.clang] a virtual implicit
           destructor is defined with the class (its virtual table), whose
           definition is ill-formed, the class complete all the same */
        if (own && entity_table[own.value()].virtual_ &&
            !tokens.files.behavior.has(LanguageFeature::RvalueReferences)) {
            /* (an instantiated class's: reported where its destructor is
               first used, require_destructor_definition; nothing is
               deleted) */
            if (instantiation_depth) {
                cxx03_ill_formed_destructors.append(c);
                implicit_destructor_errors.append(c);
                break;
            }
            (void)recovered_error_at(n.first_token(),
                                     "the implicit destructor's definition "
                                     "is ill-formed: a subobject's destructor "
                                     "is inaccessible",
                                     "class.dtor");
            cxx03_ill_formed_destructors.append(c);
            break;
        }
        if (own)
            entity_table[own].deleted = true;
        if (own && entities[own].virtual_) {
            /* [class.virtual]/17: "A function with a deleted definition
               shall not override a function that does not have a deleted
               definition." */
            /* (the functions it overrides are its direct bases'
               destructors, [class.virtual]/2: an indirect base's is
               overridden through them) */
            for (sema::Base base : c.bases()) {
                Optional<sema::Function> bd = function_or_none(
                    entity_table[base.cls()].details().destructor);
                /* ([impl.clang] the class is complete all the same: its
                   later uses are analysed) */
                if (bd && entity_table[bd.value()].virtual_ &&
                    !entity_table[bd.value()].deleted && instantiation_depth)
                    return ill_formed(n,
                                      "a function with a deleted "
                                      "definition shall not override a "
                                      "function that does not have a "
                                      "deleted definition",
                                      "class.virtual");
                if (bd && entity_table[bd].virtual_ &&
                    !entity_table[bd].deleted) {
                    (void)recovered_error_at(n.first_token(),
                                             "a function with a deleted "
                                             "definition shall not override "
                                             "a function that does not have "
                                             "a deleted definition",
                                             "class.virtual");
                    break;
                }
            }
        }
        break;
    }
    Optional<sema::Function> destructor = c.destructor();
    DynamicClass d;
    d.primary_base = index_of(primary);
    d.primary_is_virtual = primary_virtual;
    d.first_slot = vtable_slots.size();
    d.first_group = vtable_groups.size();
    /* a slot copied from a base's group, with its adjustment */
    auto copy = [&](uint32_t from) {
        vtable_slots.append(vtable_slots[from]);
        vtable_adjustments.append(vtable_adjustments[from]);
        vtable_returns.append(vtable_returns[from]);
        vtable_return_adjustments.append(0);
        vtable_own.append(false);
    };
    /* [abi:vtable-components]: the primary virtual table: the primary
       base's, then a slot per virtual function the class declares that
       overrides none of the primary base's functions */
    Optional<const DynamicClass &> pd;
    if (primary) {
        const sema::Class b = base_class_of(primary.value());
        pd = dynamic_of(b);
        for (uint32_t k = 0; k < pd->slot_count; k++)
            copy(pd->first_slot + k);
        d.slot_count = pd->slot_count;
        /* [class.virtual]/2: a virtual primary base is one subobject that
           another base of c (a virtual base, ae : virtual std::exception
           with c : virtual ae) may override functions of: c's table has
           that final overrider, called through a virtual thunk */
        if (primary_virtual)
            for (sema::Class other : c.base_classes()) {
                Optional<const DynamicClass &> od = dynamic_of(other.index());
                if (!od || other == b || !od->primary_is_virtual ||
                    base_class_of(od->primary_base) != b)
                    continue;
                for (uint32_t k = 0; k < pd->slot_count; k++) {
                    EntityIndex f = vtable_slots[od->first_slot + k];
                    uint32_t s = d.first_slot + k;
                    if (f != vtable_slots[s] &&
                        overrides_function(function_of(f),
                                           function_of(vtable_slots[s]))) {
                        vtable_slots[s] = f;
                        vtable_adjustments[s] = 0;
                    }
                }
            }
    }
    for (const DeclaredVirtual &v : declared_virtuals) {
        if (v.c != c)
            continue;
        /* the slot calls of v.f use, and the last one it overrides, the
           nearest overridden function's (a covariant one appended) */
        uint32_t first = ~0u, last = ~0u;
        for (uint32_t k = 0; k < d.slot_count; k++) {
            uint32_t s = d.first_slot + k;
            if (!overrides_function(v.f, function_of(vtable_slots[s])))
                continue;
            vtable_slots[s] = v.f;
            vtable_adjustments[s] = 0;
            vtable_own[s] = true;
            if (first == ~0u)
                first = k;
            last = k;
        }
        Optional<sema::Class> returned = returned_class(v.f);
        if (last != ~0u) {
            uint32_t use = first;
            if (entity_table[v.f].special != Entity::SpecialMember::Destructor)
                use = last;
            Optional<sema::Class> expected = vtable_returns[d.first_slot + use];
            Optional<bool> unchanged = true;
            if (returned && expected)
                unchanged = returned_at_start(returned.value(),
                                              expected.value(), c, primary);
            if (!unchanged)
                return not_supported_because(
                    v.declaration, "class.virtual",
                    "a covariant return of the class itself to a base "
                    "without virtual functions");
            /* [abi:vtable-components]: a result that needs adjusting:
               "a new slot", the overridden one keeping its return type */
            if (unchanged.value()) {
                vtable_returns[d.first_slot + use] = returned;
                entity_table.set(entity_table[v.f], &EntityDetails::vtable_slot,
                                 use);
                continue;
            }
        }
        entity_table.set(entity_table[v.f], &EntityDetails::vtable_slot,
                         d.slot_count);
        /* [abi:vtable-components]: "The entries for virtual destructors
           are actually pairs of entries.  The first destructor, called the
           complete object destructor, performs the destruction without
           calling delete() on the object.  The second destructor, called
           the deleting destructor, calls delete() after destroying the
           object." */
        uint32_t entries = 1;
        if (entities[v.f].special == Entity::SpecialMember::Destructor)
            entries = 2;
        for (uint32_t k = 0; k < entries; k++) {
            vtable_slots.append(v.f);
            vtable_adjustments.append(0);
            vtable_returns.append(returned);
            vtable_return_adjustments.append(0);
            vtable_own.append(true);
            d.slot_count++;
        }
    }
    VtableGroup primary_group;
    primary_group.first_slot = d.first_slot;
    primary_group.slot_count = d.slot_count;
    primary_group.subobject_class = c;
    vtable_groups.append(primary_group);
    vtable_group_sources.append(GroupSource{});
    /* [abi:vtable-components]: the primary virtual table's vbase offsets,
       the primary base's first ("in classes sharing a virtual table with
       a primary base class, the vcall and vbase offsets added by the
       derived class all come before the vcall and vbase offsets required
       by the base class"), then the class's other virtual bases in
       inheritance graph order */
    d.first_vbase_entry = vbase_entries.size();
    if (pd)
        for (const auto &entry :
             vbase_entries.run(pd->first_vbase_entry, pd->vbase_entry_count))
            vbase_entries.append(entry);
    for (sema::Class v : virtual_order) {
        bool seen = false;
        for (uint32_t k = d.first_vbase_entry; k < vbase_entries.size(); k++)
            seen = seen || vbase_entries[k] == v;
        if (!seen)
            vbase_entries.append(v);
    }
    d.vbase_entry_count = vbase_entries.size() - d.first_vbase_entry;
    /* then the secondary virtual tables: the primary base's own secondary
       ones, then each other dynamic base's group, each slot the class
       overrides replaced (called through a this-adjusting thunk) */
    bool across_virtual = false;
    /* the groups of a base's virtual table group that are not in one of
       its virtual bases (each virtual base's are the class's own, after
       the others) */
    auto secondary = [&](auto base, Optional<sema::Class> virtual_class,
                         const DynamicClass &bd, uint32_t from) {
        for (uint32_t g = from; g < bd.group_count; g++) {
            /* a copy: vtable_groups grows below */
            const VtableGroup bg = vtable_groups[bd.first_group + g];
            if (bg.in_virtual_base)
                continue;
            VtableGroup group;
            group.first_slot = vtable_slots.size();
            group.slot_count = bg.slot_count;
            group.subobject_class = bg.subobject_class;
            group.in_virtual_base = virtual_class;
            group.offset_in_virtual = bg.offset;
            group.virtual_primary = virtual_class && g == 0;
            for (uint32_t k = 0; k < bg.slot_count; k++) {
                copy(bg.first_slot + k);
                sema::Function own = vtable_slots.back();
                bool ambiguous = false;
                if (virtual_class) {
                    /* [class.virtual]/2: the final overrider another base
                       of c has for the virtual base's function */
                    vtable_slots.back() = virtual_base_overrider(
                        cls, virtual_class.value(), bg, k, ambiguous);
                }
                for (const DeclaredVirtual &v : declared_virtuals)
                    if (v.c == c && overrides_function(v.f, own)) {
                        vtable_slots.back() = v.f;
                        vtable_own.back() = !virtual_class;
                        ambiguous = false;
                    }
                if (vtable_slots.back() != own && virtual_class) {
                    /* [abi:mangling-special-thunks]: an overrider outside
                       the virtual base is called through a virtual thunk
                       (the lowering's, from the slot's vcall offset);
                       none in a table at a nonzero offset in it */
                    vtable_adjustments.back() = 0;
                    if (bg.offset)
                        across_virtual = true;
                }
                if (ambiguous)
                    across_virtual = true;
                /* a virtual destructor in a secondary virtual table:
                   its thunks are D1's and D0's (the lowering's) */
            }
            GroupSource source;
            source.base = base;
            source.virtual_class = virtual_class;
            source.offset = bg.offset;
            vtable_groups.append(group);
            vtable_group_sources.append(source);
        }
    };
    if (pd)
        secondary(primary.value(), {}, *pd, 1);
    for (sema::Base base : c.bases()) {
        if ((primary && field_of(base) == primary.value()) || base.is_virtual())
            continue;
        Optional<const DynamicClass &> bd = dynamic_of(base.cls());
        if (bd)
            secondary(base, {}, *bd, 0);
    }
    /* [abi:vtable-construction] category 3: then a virtual table for each
       dynamic virtual base, in inheritance graph order */
    for (sema::Class v : virtual_order) {
        Optional<const DynamicClass &> vd = dynamic_of(v);
        /* the primary virtual base's table is the class's own */
        if (vd && !allocated_with_primary(v) && !primary_of_nonvirtual_base(v))
            secondary(virtual_base_of(cls, v).value(), v, *vd, 0);
    }
    d.group_count = vtable_groups.size() - d.first_group;
    /* [class.virtual]/2: "In a derived class, if a virtual member function
       of a base class subobject has more than one final overrider the
       program is ill-formed."  A virtual base is one subobject: the
       base class subobjects of c that override its function, less those
       another of them has as a base class subobject (dominance), shall be
       one (c's own overrider decides it) */
    auto declares_overrider = [&](sema::Scope k, sema::Function g) {
        for (const DeclaredVirtual &v : declared_virtuals)
            if (v.c == k && (v.f == g || overrides_function(v.f, g)))
                return true;
        return false;
    };
    OwnedArray<SubobjectNode> graph;
    OwnedArray<uint32_t> graph_edges;
    if (!virtual_order.empty())
        subobject_graph(c, graph, graph_edges);
    for (sema::Class virtual_base : virtual_order) {
        sema::Scope v = scope_at(virtual_base.index());
        for (const DeclaredVirtual &dv : declared_virtuals) {
            if (dv.c != v || declares_overrider(c, dv.f))
                continue;
            /* the virtual base's one subobject, and the subobjects that
               have it as a base and whose class overrides the function
               (or is v), less those another such subobject has as a base
               class subobject */
            uint32_t vnode = 0;
            for (uint32_t i = 1; i < graph.size() && !vnode; i++)
                if (graph[i].of == v && graph[i].virtual_base)
                    vnode = i;
            if (!vnode)
                continue;
            OwnedArray<uint32_t> found;
            for (uint32_t i = 1; i < graph.size(); i++)
                if (declares_overrider(graph[i].of, dv.f) &&
                    subobject_reaches(graph, graph_edges, i, vnode))
                    found.append(i);
            size_t unique = 0;
            for (uint32_t f : found) {
                bool dominated = false;
                for (uint32_t o : found)
                    if (o != f && subobject_reaches(graph, graph_edges, o, f))
                        dominated = true;
                if (!dominated)
                    unique++;
            }
            if (unique > 1)
                return ill_formed(n,
                                  "if a virtual member function of a base "
                                  "class subobject has more than one final "
                                  "overrider the program is ill-formed",
                                  "class.virtual");
        }
    }
    if (across_virtual)
        return not_supported_because(
            n, "class.mi",
            "a virtual override in a secondary virtual table that is ambiguous "
            "or adjusted across a virtual base");
    /* (a deleted destructor is never defined: no deleting destructor) */
    if (destructor && entities[destructor].virtual_ &&
        !entities[destructor].deleted) {
        /* [class.dtor]/12: "At the point of definition of a virtual
           destructor (including an implicit definition), the non-array
           deallocation function is determined as if for the expression
           delete this appearing in a non-virtual destructor of the
           destructor's class": the deleting destructor's
           ([abi:mangling-special-ctor-dtor] D0) */
        /* (a declared destructor's definition determines it again,
           function_definition) */
        bool dtor_defined = entity_table[destructor].implicit;
        size_t unsupported_before = unsupported.size();
        AnalysisResult dr = AnalysisResult::WellFormed;
        {
            DiagnosticsSuppressedIf hush(diagnostics, !dtor_defined);
            Optional<sema::Declared> deallocation_out =
                declared_or_none(d.deallocation);
            dr = usual_deallocation(
                n, c, {Deallocation::ClassComplete, Deallocation::AtDefinition},
                deallocation_out, d.deallocation_sized);
            d.deallocation = index_of(deallocation_out);
        }
        /* (before C++11, no usual deallocation function, reported: clang
           [impl.clang] goes on with the class, which stays declared and
           usable; from C++11 the destructor is deleted, [class.dtor]/6) */
        if (dr == AnalysisResult::IllFormed && dtor_defined &&
            !tokens.files.behavior.has(LanguageFeature::RvalueReferences) &&
            unsupported.size() == unsupported_before) {
            record_recovered_error();
            if (entity_table[destructor].implicit)
                implicit_destructor_errors.append(c);
            d.deallocation = {};
            d.deallocation_sized = false;
            dr = AnalysisResult::WellFormed;
        }
        /* [class.dtor]/6 (C++11): no usable deallocation function deletes
           the destructor; [impl.clang] one that overrides a non-deleted
           virtual one is an error clang reports at the class, which stays declared */
        if (dr == AnalysisResult::IllFormed && dtor_defined &&
            tokens.files.behavior.has(LanguageFeature::RvalueReferences) &&
            unsupported.size() == unsupported_before &&
            entity_table[destructor].implicit && !c.bases().empty()) {
            record_recovered_error();
            entity_table[destructor].deleted = true;
            implicit_destructor_errors.append(c);
            d.deallocation = {};
            d.deallocation_sized = false;
            dr = AnalysisResult::WellFormed;
        }
        if (dr != AnalysisResult::WellFormed) {
            if (dtor_defined)
                return dr;
            unsupported.resize(unsupported_before);
            d.deallocation = {};
            d.deallocation_sized = false;
        }
        if (d.deallocation && dtor_defined &&
            ((entity_table[d.deallocation].access == Access::Private &&
              entity_table[d.deallocation].enclosing != c) ||
             entity_table[d.deallocation].deleted))
        /* [class.dtor]/6: the destructor is deleted when the lookup
               "results in an ambiguity or in a function that is deleted
               or inaccessible from the destructor" (access from the
               class is not followed) */
        {
            if (!tokens.files.behavior.has(LanguageFeature::RvalueReferences))
                return not_supported_because(
                    n, "class.dtor",
                    "a virtual destructor whose operator delete is deleted or "
                    "not public, before C++11");
            entity_table[destructor].deleted = true;
            d.deallocation = {};
            d.deallocation_sized = false;
        }
    }
    /* the key function is among all the class's virtual functions,
       overriders too, in declaration order.  A local class has none: its
       members are defined in it or nowhere ([class.local]), and its
       virtual table and type information are this translation unit's */
    bool local = is_local_class(c);
    for (const DeclaredVirtual &v : declared_virtuals)
        if (v.c == c && !local && !d.key_function && !entities[v.f].pure &&
            !entities[v.f].inline_)
            d.key_function = v.f;
    for (uint32_t k = d.first_slot; k < vtable_slots.size(); k++)
        if (entities[vtable_slots[k]].pure)
            d.abstract = true;
    if (d.abstract) {
        /* a member declared while the class was incomplete whose type
           has the class by value (a static data member, a member
           function's parameter or return type): [basic.def]/5 and
           [class.abstract]/3, which clang applies at the closing } */
        TypeIndex self = x.type.unqualified();
        const EntityMark after_class = entity_mark_after(c);
        for (uint32_t created = 0;
             created < entities_created_since(after_class); created++) {
            const Entity &m =
                entity_table[entity_created_since(after_class, created)];
            if (m.enclosing != c)
                continue;
            const struct Type &t = type_table[m.type.unqualified()];
            if (m.kind == Entity::Kind::Variable && !m.nonstatic_member) {
                QualifiedType u = m.type;
                u = element_type(u);
                if (u.unqualified() == self)
                    return ill_formed(n,
                                      "a static data member of the class's "
                                      "own abstract type",
                                      "class.abstract");
                continue;
            }
            if (m.kind != Entity::Kind::Function ||
                t.kind != Type::Kind::Function)
                continue;
            if (t.operand.unqualified() == self)
                return ill_formed(n,
                                  "an abstract class shall not be used as a "
                                  "function return type",
                                  "class.abstract");
            CheckedSpan<const QualifiedType> ps =
                type_table.parameters(m.type.unqualified());
            for (uint32_t i = 0; i < t.parameter_count; i++)
                if (ps[i].unqualified() == self)
                    return ill_formed(n,
                                      "an abstract class shall not be used "
                                      "as a parameter type",
                                      "class.abstract");
        }
    }
    dynamic_classes.append(d);
    dynamic_marks.resize_zeroed(c.index().index() + 1);
    dynamic_marks[c] = 1;
    entity_table.set(entity_table[c], &EntityDetails::dynamic,
                     dynamic_classes.size());
    return AnalysisResult::WellFormed;
}

/*
 * After class c's layout: each secondary virtual table's subobject offset
 * (its base subobject's offset plus the table's offset in that base) and
 * the adjustment of each slot the class overrides there ([abi:mangling-special-thunks]: a
 * non-virtual thunk subtracts the subobject's offset from this) and to the
 * result of a covariant overrider.
 */
void SemanticAnalysis::dynamic_class_offsets(sema::Class c)
{
    Optional<const DynamicClass &> d = dynamic_of(class_of(c.index()));
    if (!d)
        return;
    for (uint32_t g = d->first_group; g < d->first_group + d->group_count;
         g++) {
        VtableGroup &group = vtable_groups[g];
        const GroupSource &source = vtable_group_sources[g];
        if (source.base)
            group.offset =
                entity_table[source.base].details().offset + source.offset;
        for (uint32_t k = 0; k < group.slot_count; k++) {
            uint32_t slot = group.first_slot + k;
            if (vtable_own[slot])
                vtable_adjustments[slot] = -static_cast<int64_t>(group.offset);
            Optional<sema::Class> expected = vtable_returns[slot];
            if (!expected)
                continue;
            Optional<sema::Class> returned =
                returned_class(function_of(vtable_slots[slot]));
            /* (the same class needs none, whether it was analysed or not) */
            vtable_return_adjustments[slot] = 0;
            /* (an override recovered after a return type error returns no
               class: nothing to adjust) */
            if (!returned || returned == expected)
                continue;
            vtable_return_adjustments[slot] = static_cast<int64_t>(
                base_path_offset(returned.value(), expected->to_class()));
        }
    }
}

/* [class.abstract]/2: whether t is (an array of) an abstract class */
bool SemanticAnalysis::abstract_class(QualifiedType t) const
{
    Optional<sema::Class> k = element_class(t);
    if (!k)
        return false;
    Optional<const DynamicClass &> d = dynamic_of(k.value());
    return d && d->abstract;
}

/*
 * [class.cdtor]/4: "When a virtual function is called directly or
 * indirectly from a constructor or from a destructor ... the function
 * called is the final overrider in the constructor's or destructor's
 * class and not one overriding it in a more-derived class": [abi:vtable-ctor]
 * the constructor stores its class's virtual table pointer after the
 * bases are constructed, before the members.  The statement that does,
 * 0 when class c is not dynamic.
 */
SemanticIndex SemanticAnalysis::vtable_pointer_store(sema::Class c,
                                                     TokenIndex at)
{
    if (!c.dynamic())
        return {};
    ExpressionMeaning self;
    if (this_pointer(at, self) != AnalysisResult::WellFormed)
        return {};
    ExpressionMeaning stored;
    stored.type = QualifiedType::make(
        type_table.fundamental(FundamentalType::Void), cv_none);
    stored.category = ValueCategory::Prvalue;
    stored.evaluation = Constness::NotConstant;
    SemanticIndex e = expression_node(SemanticNode::Kind::VtablePointerStore,
                                      stored, at, self.node, c.index());
    return statement_node(SemanticNode::Kind::ExpressionStatement, at, e);
}

/*
 * [impl.clang] Nothing can observe the pointer in a destructor that runs no
 * code of its own or of its members: its body is empty and no member has a
 * non-trivial destructor, or the class is final and the pointer is already
 * its own.  Storing it would name the virtual table, and so emit the table
 * and every virtual function of a class template's specialization that
 * nothing else needs.
 */
bool SemanticAnalysis::destructor_vtable_store_unneeded(sema::Class c)
{
    const Entity &x = entity_table[c];
    if (x.final_)
        return true;
    bool destroyed = false;
    for (sema::Field field : c.data_members()) {
        Optional<sema::Class> k = element_class(field.type());
        destroyed = k &&
                    entity_table[k.value()].kind == Entity::Kind::ClassType &&
                    destroys(k.value());
        if (destroyed)
            break;
    }
    return !destroyed;
}

} // namespace cplusplus
