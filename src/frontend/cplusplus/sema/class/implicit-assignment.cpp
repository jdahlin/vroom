/*
 * implicit-assignment.cpp: [class.copy.assign] Copy/move assignment
 * operators, the implicitly-declared ones.
 *
 * [class.copy.assign]/2: "If the class definition does not explicitly
 * declare a copy assignment operator, one is declared implicitly.  If the
 * class definition declares a move constructor or move assignment operator,
 * the implicitly declared copy assignment operator is defined as deleted;
 * otherwise, it is defined as defaulted."  /3: the move assignment operator
 * is declared "if and only if (3.1) X does not have a user-declared copy
 * constructor, (3.2) X does not have a user-declared move constructor, (3.3)
 * X does not have a user-declared copy assignment operator, and (3.4) X does
 * not have a user-declared destructor".  /9: trivial when the class has no
 * virtual functions or virtual bases and each base's and member's is: a
 * trivial one copies the bytes (assigned_bitwise, no entity); the others
 * are declared here, as entities like the implicit constructors
 * (declare_implicit), and defined at the end of the class
 * (implicit_definitions) as /12 and /13 say: "The implicitly-defined
 * copy/move assignment operator for a non-union class X performs memberwise
 * copy/move assignment of its subobjects.  The direct base classes of X are
 * assigned first, in the order of their declaration in the
 * base-specifier-list, and then the immediate non-static data members of X
 * are assigned, in the order in which they were declared in the class
 * definition.  Let x be either the parameter of the function or, for the
 * move operator, an xvalue referring to the parameter.  Each subobject is
 * assigned in the manner appropriate to its type: (13.1) if the subobject is
 * of class type, as if by a call to operator= with the subobject as the
 * object expression and the corresponding subobject of x as a single
 * function argument; (13.2) if the subobject is an array, each element is
 * assigned, in the manner appropriate to the element type; (13.3) if the
 * subobject is of scalar type, the built-in assignment operator is used."
 *
 * What analysis does not declare, so that the assignment of such a class is
 * refused where it is used, as before: a union, a class with virtual bases,
 * an array of class type that is not assigned bytewise, a subobject whose
 * assignment operator is a template, protected, takes a non-const reference,
 * or is ambiguous.
 */
#include "../../cplusplus-internal.h"
#include "frontend/cplusplus/sema.h"

namespace cplusplus
{

/* whether f is a move assignment operator X& operator=(X&&) of class c
   ([class.copy.assign]/3), without default arguments */
bool SemanticAnalysis::move_assignment_operator(EntityIndex f,
                                                EntityIndex c) const
{
    const Entity &x = entity_table[f];
    /* (a function template's specialization is none, whatever its
       parameter) */
    if (x.instantiation || !(x.nonstatic_member || x.explicit_object) ||
        x.enclosing != c || !x.operator_function ||
        x.details().implemented != PreprocessingOpOrPunc::Equal)
        return false;
    const struct Type &function = type_table[x.type.unqualified()];
    uint32_t object_parameters = 0;
    if (x.explicit_object)
        object_parameters = 1;
    if (function.parameter_count != 1 + object_parameters || function.variadic)
        return false;
    QualifiedType p =
        type_table.parameters(x.type.unqualified())[object_parameters];
    const struct Type &r = type_table[p.unqualified()];
    if (r.kind != Type::Kind::RvalueReference)
        return false;
    const struct Type &t = type_table[r.operand.unqualified()];
    return t.kind == Type::Kind::ClassType && t.entity == c;
}

/* whether member function f is deleted: by its flag, which a member
   function's body sets once analysed (a specialization's after the class
   that uses it), or by a declaration whose function-body is = delete */
bool SemanticAnalysis::declared_deleted(EntityIndex f) const
{
    if (entity_table[f].deleted)
        return true;
    for (uint32_t d = entity_table[f].first_declaration; d;
         d = entity_table.declaration(d).next) {
        auto definition =
            entity_table.declaration(d).node.function_definition();
        if (definition && definition.function_body().deleted())
            return true;
    }
    return false;
}

/*
 * [class.copy.assign]/7.1: union u (or a union's member class u) has "a
 * variant member with a non-trivial corresponding assignment operator", or
 * one that cannot be assigned: a member class with an assignment operator
 * entity (a trivial one is none), a deleted implicit copy one, or such a
 * member of its own.  False where analysis cannot tell.
 */
bool SemanticAnalysis::variant_member_prevents_assignment(EntityIndex u,
                                                          bool move)
{
    OwnedArray<EntityIndex> classes;
    subobject_classes(u, classes);
    for (EntityIndex m : classes) {
        if (entity_table[m].kind != Entity::Kind::ClassType)
            continue;
        uint32_t name = operator_name(PreprocessingOpOrPunc::Equal);
        for (EntityIndex f = entity_table.find(m, name);
             f && entity_table[f].enclosing == m;
             f = entity_table[f].details().next_overload)
            if (!entity_table[f].constraint_unsatisfied &&
                !entity_table[f].trivial_assignment &&
                (copy_assignment_operator(f, m) ||
                 (move && move_assignment_operator(f, m))))
                return true;
        if (!move && copy_assignment_deleted(m))
            return true;
        if (variant_member_prevents_assignment(m, move))
            return true;
    }
    return false;
}

/* whether a member function template operator= of class k (held by the
   chain headed by head) has a specialization for an xvalue of k that takes
   it by rvalue reference ([temp.deduct.call]) */
bool SemanticAnalysis::move_assigned_by_template(EntityIndex k,
                                                 EntityIndex head,
                                                 bool &non_throwing)
{
    ExpressionMeaning from;
    from.category = ValueCategory::Xvalue;
    from.type = entity_table[k].type;
    from.evaluation = Constness::NotConstant;
    OwnedArray<OverloadCandidate> found;
    size_t unsupported_before = unsupported.size();
    AnalysisResult r = AnalysisResult::WellFormed;
    {
        DiagnosticsSuppressed hush(diagnostics);
        r = member_template_candidates(
            SyntaxRef(), entity_table[head].details().member_templates, true,
            {&from, 1}, found);
    }
    unsupported.resize(unsupported_before);
    if (r != AnalysisResult::WellFormed)
        return false;
    for (const OverloadCandidate &candidate : found) {
        const Entity &f = entity_table[candidate.function];
        const struct Type &parameter =
            type_table[type_table.parameters(f.type.unqualified())[0]
                           .unqualified()];
        if (f.deleted || parameter.kind != Type::Kind::RvalueReference ||
            parameter.operand.unqualified() !=
                entity_table[k].type.unqualified())
            continue;
        if (!type_table[f.type.unqualified()].non_throwing)
            non_throwing = false;
        return true;
    }
    return false;
}

/*
 * [class.copy.assign]/1: X& operator=(X) takes its parameter by value, which
 * [dcl.init]/17.6.2 initializes from the source: from a const lvalue by k's
 * copy constructor, from an xvalue by its move constructor (the copy one
 * where it has none, [over.match.funcs]).  Whether that constructor is
 * the one non-template, public, not deleted constructor of its kind, so the
 * assignment is usable; non_throwing is cleared when it may throw
 * ([except.spec]/8).  False where analysis does not follow overload
 * resolution (a constructor template, an X& copy constructor, a move
 * constructor defaulted without an entity).
 */
bool SemanticAnalysis::value_parameter_constructible(EntityIndex k, bool move,
                                                     bool &non_throwing) const
{
    /* [over.match.best]/2.4: a constructor template that is no better
       match loses to the non-template copy or move constructor; for a
       const lvalue none is better, for an xvalue one taking U&& is better
       than a copy constructor's const X& */
    bool templated = has_user_constructor_template(k);
    EntityIndex copy{}, moving{};
    uint32_t copies = 0, movings = 0;
    for (EntityIndex f : constructors_of(k)) {
        if (!copy_or_move_constructor(k, f))
            continue;
        const struct Type &p =
            type_table[type_table
                           .parameters(entity_table[f].type.unqualified())[0]
                           .unqualified()];
        if (p.kind == Type::Kind::RvalueReference) {
            moving = f;
            movings++;
        } else if (p.operand.cv().has(cv_const)) {
            copy = f;
            copies++;
        } else {
            return false;
        }
    }
    EntityIndex chosen = copy;
    uint32_t count = copies;
    if (move) {
        if ((!movings && entity_table[k].defaulted_move_constructor) ||
            (!movings && templated))
            return false;
        if (movings) {
            chosen = moving;
            count = movings;
        }
    }
    if (count != 1 || declared_deleted(chosen) ||
        entity_table[chosen].access != Access::Public)
        return false;
    if (!type_table[entity_table[chosen].type.unqualified()].non_throwing)
        non_throwing = false;
    return true;
}

/*
 * [class.copy.assign]/7: whether the assignment of a subobject of class k,
 * from a const lvalue (the copy) or an xvalue (the move, /13's "x"), is
 * usable or makes the assignment operator of class c deleted: "a non-static
 * data member or direct base class that cannot be copied/moved because
 * overload resolution ([over.match]), as applied to find the corresponding
 * assignment operator, results in an ambiguity or a function that is deleted
 * or inaccessible".  Unknown where analysis does not follow overload
 * resolution.  non_throwing is cleared when the operator chosen may throw
 * ([except.spec]/8: the implicit one's specification allows what its
 * subobjects' operators do).
 */
SemanticAnalysis::AssignmentUse
SemanticAnalysis::subobject_assignment(EntityIndex k, EntityIndex c, bool move,
                                       bool &non_throwing, bool &nonconst_form)
{
    if (entity_table[k].kind != Entity::Kind::ClassType)
        return AssignmentUse::Unknown;
    LookupResult found = lookup_qualified(
        k, operator_name(PreprocessingOpOrPunc::Equal), LookupFilter::Any);
    if (found.ambiguous)
        return AssignmentUse::Unknown;
    /* [class.copy.assign]/2, /3: beside operator= templates and operators
       taking another type, a trivial implicit one is no entity; an exact
       match, it beats them ([over.match.best]/2.4, [over.ics.rank]/3.2).
       Where no move one is implicit (/3.1, /3.4) a template may beat the
       copy one for an xvalue */
    const Entity &kx = entity_table[k];
    bool move_may_be_template =
        move && !kx.defaulted_move_assignment &&
        (declares_copy_constructor(k) ||
         (kx.details().destructor &&
          !entity_table[kx.details().destructor].implicit));
    if ((found.entity || found.unknown) &&
        kx.defaulted_copy_assignment == kx.defaulted_move_assignment &&
        !move_may_be_template && !restricted_trivial_assignment(k) &&
        assigned_bitwise(k)) {
        if (copy_assignment_deleted(k) || bytewise_const_member(k))
            return AssignmentUse::Deleted;
        return AssignmentUse::Usable;
    }
    /* /7.1: a union's defaulted or implicit operator, deleted for such a
       variant member */
    if (kx.union_) {
        bool declared = false;
        for (EntityIndex f = found.entity; f && entity_table[f].enclosing == k;
             f = entity_table[f].details().next_overload)
            if (!entity_table[f].implicit &&
                !entity_table[f].constraint_unsatisfied &&
                (copy_assignment_operator(f, k) ||
                 move_assignment_operator(f, k)))
                declared = true;
        if (!declared && variant_member_prevents_assignment(k, move))
            return AssignmentUse::Deleted;
    }
    if (found.unknown)
        return AssignmentUse::Unknown;
    if (!found.entity) {
        /* no operator= at all: the bytes are copied */
        if (!assigned_bitwise(k))
            return AssignmentUse::Unknown;
        if (copy_assignment_deleted(k) || bytewise_const_member(k))
            return AssignmentUse::Deleted;
        return AssignmentUse::Usable;
    }
    bool has_templates = static_cast<bool>(
        entity_table[found.entity].details().member_templates);
    bool other_class_op = false;
    /* the candidates for the source: a const lvalue binds to X, const X&;
       an xvalue also to X&& */
    EntityIndex copy = 0, moving = 0, nonconst_copy = 0;
    uint32_t copies = 0, movings = 0;
    bool defaulted_usable = false;
    bool nonpublic_move = false;
    bool from_base = false;
    /* /7: X& operator=(X&) makes the implicit one nonconst only where no
       const X& (or by-value, or defaulted) form copies a const source */
    bool saw_nonconst = false, const_copy = false;
    for (EntityIndex overload : overloads_of(found.entity)) {
        const Entity &x = entity_table[overload];
        if (x.enclosing != k && entity_table[found.entity].enclosing == k &&
            x.kind == Entity::Kind::Function) {
            /* [namespace.udecl]/15: a base's, brought in beside the
               class's own, takes a worse conversion than an own exact
               match */
            from_base = true;
            continue;
        }
        if (x.enclosing != k || x.kind != Entity::Kind::Function ||
            !x.nonstatic_member || !x.operator_function ||
            x.details().implemented != PreprocessingOpOrPunc::Equal)
            return AssignmentUse::Unknown;
        /* [over.match.viable]/3: one whose requires-clause is not satisfied
           is no candidate (std::pair's constrained copy assignment beside
           the deleted one) */
        if (x.constraint_unsatisfied)
            continue;
        const struct Type &function = type_table[x.type.unqualified()];
        if (function.parameter_count != 1 || function.variadic ||
            x.details().default_arguments || x.member_cv.has(cv_const))
            return AssignmentUse::Unknown;
        QualifiedType p = type_table.parameters(x.type.unqualified())[0];
        const struct Type &r = type_table[p.unqualified()];
        const struct Type &referred = type_table[r.operand.unqualified()];
        bool of_k =
            referred.kind == Type::Kind::ClassType && referred.entity == k;
        if (r.kind == Type::Kind::ClassType && r.entity == k) {
            /* by value: initialized from the source by a copy or move
               constructor */
            if (!copies_bytes(k) &&
                !value_parameter_constructible(k, move, non_throwing))
                return AssignmentUse::Unknown;
            copy = overload;
            copies++;
            const_copy = true;
        } else if (r.kind == Type::Kind::LvalueReference && of_k) {
            if (!r.operand.cv().has(cv_const)) {
                /* [class.copy.assign]/7: the X& form: not viable for a
                   const source, so the class's implicit one is X&
                   operator=(X&) (nonconst_form), and an xvalue binds
                   to it no more than to a const X& (below) */
                if (r.operand.cv().has(cv_volatile))
                    return AssignmentUse::Unknown;
                saw_nonconst = true;
                nonconst_copy = overload;
            } else {
                const_copy = true;
            }
            copy = overload;
            copies++;
        } else if (r.kind == Type::Kind::RvalueReference && of_k) {
            moving = overload;
            movings++;
            if (x.access != Access::Public)
                nonpublic_move = true;
        } else if (r.kind == Type::Kind::ClassType ||
                   (r.kind == Type::Kind::LvalueReference &&
                    referred.kind == Type::Kind::ClassType)) {
            /* another class: viable through a conversion not analysed,
               but strictly worse than an exact-match copy/move operator=
               ([over.ics.rank]/3.2) */
            other_class_op = true;
        }
        /* operator=(int) and the like: no candidate for this source */
    }
    if (saw_nonconst && !const_copy &&
        !entity_table[k].defaulted_copy_assignment)
        nonconst_form = true;
    /* beside X& operator=(const X&) = default, the X& form binds neither
       a const lvalue nor an xvalue: not one of the source's candidates */
    if (saw_nonconst && entity_table[k].defaulted_copy_assignment) {
        copies--;
        if (copy == nonconst_copy)
            copy = EntityIndex();
        nonconst_copy = EntityIndex();
    }
    /* X& operator=(const X&) = default and X& operator=(X&&) = default
       are no entities (defaulted_copy_assignment): usable as a trivial
       one is, when the class's bytes are assigned */
    /* (a defaulted move operator with no entity beside an implicit copy
       one, or with a subobject that cannot be moved, is deleted, and
       ignored, /7) */
    bool move_ignored = copy && entity_table[copy].implicit;
    if (!move_ignored && move && !movings && copies &&
        kx.defaulted_move_assignment) {
        OwnedArray<EntityIndex> classes;
        subobject_classes(k, classes);
        bool ignored_throwing = true, ignored_nonconst = false;
        for (EntityIndex m : classes)
            if (subobject_assignment(m, k, true, ignored_throwing,
                                     ignored_nonconst) ==
                AssignmentUse::Deleted)
                move_ignored = true;
    }
    if ((!move && !copies && kx.defaulted_copy_assignment) ||
        (move && !movings && !move_ignored &&
         (kx.defaulted_move_assignment ||
          (!copies && kx.defaulted_copy_assignment)))) {
        /* [class.copy.assign]/9: the defaulted copy assignment operator
           is trivial whatever the class's other assignment operators are,
           when no virtual function and no subobject's assignment (checked
           below) prevents it: a user-declared move assignment operator
           (movings) does not make the copy of the class an operator
           function ([class.copy.assign]/1: it is its own declaration);
           with a move one that is not public the enclosing class's
           operators are not followed (its triviality is not told) */
        bool copy_of_user_move =
            !move && movings && kx.defaulted_copy_assignment &&
            !kx.defaulted_move_assignment && !nonpublic_move;
        if (!assigned_bitwise(k) && !kx.defaulted_move_assignment &&
            !copy_of_user_move)
            return AssignmentUse::Unknown;
        if (kx.defaulted_move_assignment && kx.defaulted_copy_assignment)
            return AssignmentUse::Unknown;
        /* a trivial defaulted one beside user-declared ones */
        bool trivially = true;
        OwnedArray<EntityIndex> classes;
        subobject_classes(k, classes);
        for (EntityIndex m : classes)
            if (!assigned_bitwise(m))
                trivially = false;
        if (!trivially || kx.details().dynamic)
            return AssignmentUse::Unknown;
        if (bytewise_const_member(k))
            return AssignmentUse::Deleted;
        if (kx.defaulted_copy_assignment && !copies) {
            copies = 1;
            copy = 0;
            defaulted_usable = true;
        }
        if (kx.defaulted_move_assignment && !movings) {
            movings = 1;
            moving = 0;
            defaulted_usable = true;
        }
    }
    /* [impl.clang] before C++11 a defaulted move assignment's subobject
       has no overload resolution: its copy assignment operator is called,
       whatever member templates the class has (p28-cxx11.cpp's C++98
       run) */
    if (move && !movings && copies == 1 &&
        !tokens.files.behavior.has(LanguageFeature::RvalueReferences))
        move = false;
    EntityIndex chosen = copy;
    uint32_t count = copies;
    if (move && movings) {
        chosen = moving;
        count = movings;
    }
    /* [over.match.best]/2.6: of two copy assignment operators that are
       both viable, the more constrained is called (std::pair's
       `operator=(const pair&) = delete` and the constrained definition) */
    if (count > 1 && copy && !move) {
        EntityIndex constrained;
        uint32_t constrained_count = 0, other_count = 0;
        for (EntityIndex overload : overloads_of(found.entity)) {
            const Entity &x = entity_table[overload];
            if (x.enclosing != k || x.kind != Entity::Kind::Function ||
                x.constraint_unsatisfied ||
                !copy_assignment_operator(overload, k))
                continue;
            if (x.trailing_requires) {
                constrained = overload;
                constrained_count++;
            } else {
                other_count++;
            }
        }
        if (constrained_count == 1 && other_count == count - 1) {
            copy = constrained;
            count = 1;
            copies = 1;
        }
    }
    if (count > 1)
        return AssignmentUse::Unknown;
    /* [class.copy.assign]/7.4, [temp.over]/1: an xvalue's corresponding
       operator beside a deleted copy one may be a member template's
       specialization taking X&&, which binds it better
       ([over.ics.rank]/3.2.3) */
    if (move && !movings && has_templates && !other_class_op && !from_base &&
        copy && declared_deleted(copy) &&
        move_assigned_by_template(k, found.entity, non_throwing))
        return AssignmentUse::Usable;
    /* [over.match.best]/2.4, [over.ics.rank]/3.2: a non-template exact-match
       copy/move operator= beats member templates and operators taking another
       class; otherwise their viability is not analysed */
    /* (an xvalue beside a non-template copy and templates that take no X&&:
       the templates bind it no better than const X&, which the non-template
       wins, as std::pair's operator=(const pair<U1, U2>&) under a class
       derived from it) */
    bool templates_lose = false;
    if (has_templates && move && !movings && count && !other_class_op &&
        !from_base && !move_assigned_by_template(k, found.entity, non_throwing))
        templates_lose = true;
    if ((has_templates && (!count || (move && !movings && !templates_lose))) ||
        (other_class_op && !count) || (from_base && !count))
        return AssignmentUse::Unknown;
    /* an xvalue does not bind to X&: no viable function */
    if (chosen && chosen == nonconst_copy && move)
        return AssignmentUse::Deleted;
    if (!chosen && count && defaulted_usable)
        return AssignmentUse::Usable;
    if (!chosen)
        return AssignmentUse::Deleted;
    const Entity &f = entity_table[chosen];
    if (declared_deleted(chosen))
        return AssignmentUse::Deleted;
    if (!type_table[f.type.unqualified()].non_throwing)
        non_throwing = false;
    if (f.access == Access::Private) {
        if (grants(k, c))
            return AssignmentUse::Usable;
        return AssignmentUse::Deleted;
    }
    /* [class.protected]: a protected operator of a base is accessible to
       the derived class's implicit one; of a member's class it is not
       told apart from that here */
    if (f.access == Access::Protected) {
        bool ambiguous = false;
        bool member = false;
        const Entity &derived = entity_table[c];
        for (EntityIndex member_index : members_of(derived)) {
            const Entity &m = entity_table[member_index];
            if (!m.base_subobject && element_class(m.type) == k)
                member = true;
        }
        if (!member && base_step(c, k, ambiguous) && !ambiguous)
            return AssignmentUse::Usable;
        /* a member of class k is named through k, not through c: only a
           friend of k may ([class.protected]/1; a base k of c too does
           not make the member's operator accessible) */
        if (member) {
            if (grants(k, c))
                return AssignmentUse::Usable;
            return AssignmentUse::Deleted;
        }
    }
    if (f.access != Access::Public)
        return AssignmentUse::Unknown;
    return AssignmentUse::Usable;
}

/* an explicitly defaulted assignment declared protected or private is an
   entity (implicit_assignments), so that overload resolution checks its
   access; where none could be declared (a union, virtual bases, a subobject
   analysis does not follow) the access would go unchecked */
AnalysisResult SemanticAnalysis::defaulted_assignment_access(EntityIndex c,
                                                             SyntaxRef n)
{
    bool copy =
        entity_table[c].details().defaulted_copy_access != Access::Public;
    bool move =
        entity_table[c].details().defaulted_move_access != Access::Public;
    if (!copy && !move)
        return AnalysisResult::WellFormed;
    EntityIndex head =
        entity_table.find(c, operator_name(PreprocessingOpOrPunc::Equal));
    for (EntityIndex f = head; f && entity_table[f].enclosing == c;
         f = entity_table[f].details().next_overload) {
        if (!entity_table[f].implicit)
            continue;
        if (copy_assignment_operator(f, c))
            copy = false;
        else if (move_assignment_operator(f, c))
            move = false;
    }
    if (copy || move)
        return not_supported_because(
            n, "dcl.fct.def.default",
            "a defaulted assignment that is not public and could not be "
            "declared");
    return AnalysisResult::WellFormed;
}

/*
 * Whether the assignment of class c is not trivial ([class.copy.assign]/9):
 * it has virtual functions, or a subobject's assignment is not.
 */
bool SemanticAnalysis::assignment_not_trivial(EntityIndex c)
{
    if (entity_table[c].details().dynamic)
        return true;
    OwnedArray<EntityIndex> classes;
    subobject_classes(c, classes);
    bool from_non_const = copy_assignment_needs_non_const(c);
    for (EntityIndex k : classes)
        if (entity_table[k].kind == Entity::Kind::ClassType &&
            ((!assigned_bitwise(k) && !subobject_assigned_by_defaults(k)) ||
             (from_non_const && non_const_source_calls_function(k))))
            return true;
    return false;
}

/* [temp.over]/1: whether the operator= templates held of class k have a
   specialization for an xvalue of k taking k&& ([temp.deduct.call]/3: U
   deduced as k); one that cannot be told counts as one */
bool SemanticAnalysis::template_moves_assignment(EntityIndex k,
                                                 EntityIndex held)
{
    ExpressionMeaning from;
    from.category = ValueCategory::Xvalue;
    from.type =
        QualifiedType::make(entity_table[k].type.unqualified(), cv_none);
    from.evaluation = Constness::NotConstant;
    OwnedArray<OverloadCandidate> found;
    AnalysisResult r{};
    size_t unsupported_before = unsupported.size();
    {
        DiagnosticsSuppressed hush(diagnostics);
        r = member_template_candidates(current_declaration, held, true,
                                       {&from, 1}, found);
    }
    unsupported.resize(unsupported_before);
    if (r != AnalysisResult::WellFormed)
        return true;
    for (const OverloadCandidate &candidate : found) {
        QualifiedType p = type_table.parameters(
            entity_table[candidate.function].type.unqualified())[0];
        const struct Type &parameter = type_table[p.unqualified()];
        if (parameter.kind == Type::Kind::RvalueReference &&
            parameter.operand.unqualified() ==
                entity_table[k].type.unqualified())
            return true;
    }
    return false;
}

/* [over.match.best]/2.4, [over.ics.rank]/3.2.3: whether a subobject of
   class c is move-assigned by an operator= member template: an xvalue of
   its class binds a template's U&& better than a const K&, unless the
   class declares a move assignment operator (an exact non-template) */
bool SemanticAnalysis::subobject_moved_by_template(EntityIndex c)
{
    OwnedArray<EntityIndex> classes;
    subobject_classes(c, classes);
    uint32_t name = operator_name(PreprocessingOpOrPunc::Equal);
    for (EntityIndex k : classes) {
        if (entity_table[k].kind != Entity::Kind::ClassType)
            continue;
        if (subobject_moved_by_template(k))
            return true;
        LookupResult found = lookup_qualified(k, name, LookupFilter::Any);
        EntityIndex held;
        if (found.unknown && found.unknown_entity &&
            member_function_template_of(found.unknown_entity))
            held = found.unknown_entity;
        else if (found.entity)
            held = member_templates_of(found.entity);
        if (!held || entity_table[k].defaulted_move_assignment)
            continue;
        /* only template<class U> operator=(U&&): viable for any xvalue
           (one taking U& binds none; more parameters may be SFINAE) */
        OwnedArray<TemplateRef> group;
        function_template_overloads(held, group);
        bool forwarding = false;
        for (TemplateRef g : group) {
            const FunctionTemplate &t = function_templates[g];
            if (t.parameter_count != 1)
                continue;
            const struct Type &ft =
                type_table[entity_table[t.entity].type.unqualified()];
            if (ft.kind != Type::Kind::Function || ft.parameter_count != 1)
                continue;
            QualifiedType p = type_table.parameters(
                entity_table[t.entity].type.unqualified())[0];
            const struct Type &r = type_table[p.unqualified()];
            if (r.kind == Type::Kind::RvalueReference && !r.operand.cv() &&
                type_table[r.operand.unqualified()].kind ==
                    Type::Kind::TemplateParameter)
                forwarding = true;
        }
        if (!forwarding)
            continue;
        /* [temp.deduct]/8: a specialization for U = K whose substitution
           fails is no candidate (llvm::StringRef's operator=(T&&) = delete
           for std::string alone, enable_if): the defaulted copy assigns */
        if (!template_moves_assignment(k, held))
            continue;
        bool declares_move = false;
        for (EntityIndex overload : overloads_of(found.entity))
            if (entity_table[overload].kind == Entity::Kind::Function &&
                move_assignment_operator(overload, k))
                declares_move = true;
        if (!declares_move)
            return true;
    }
    return false;
}

/* an implicitly-declared copy assignment operator X& operator=(const X&)
   or move assignment operator X& operator=(X&&) of class c, public and
   inline, deleted or to be defined at the class's end */
void SemanticAnalysis::declare_implicit_assignment(EntityIndex c,
                                                   ImplicitMember kind,
                                                   bool deleted,
                                                   bool non_throwing,
                                                   bool nonconst)
{
    bool move = kind == ImplicitMember::MoveAssignment;
    QualifiedType self =
        QualifiedType::make(entity_table[c].type.unqualified(), cv_none);
    QualifiedType result =
        QualifiedType::make(type_table.lvalue_reference_to(self), cv_none);
    QualifiedType parameter;
    Qualifiers source_cv = cv_const;
    if (nonconst)
        source_cv = cv_none;
    if (move)
        parameter =
            QualifiedType::make(type_table.rvalue_reference_to(self), cv_none);
    else
        parameter = QualifiedType::make(
            type_table.lvalue_reference_to(QualifiedType::make(
                entity_table[c].type.unqualified(), source_cv)),
            cv_none);
    QualifiedType type = QualifiedType::make(
        type_table.function(result, {&parameter, 1}, false, non_throwing),
        cv_none);
    uint32_t name = operator_name(PreprocessingOpOrPunc::Equal);
    EntityIndex e = entity_table.make(Entity::Kind::Function, name, c);
    Entity &f = entity_table[e];
    f.type = type;
    f.nonstatic_member = true;
    f.operator_function = true;
    entity_table.set(f, &EntityDetails::implemented,
                     PreprocessingOpOrPunc::Equal);
    f.inline_ = true;
    f.defined = true;
    f.implicit = true;
    f.deleted = deleted;
    f.trivial_assignment =
        !assignment_not_trivial(c) && !(move && subobject_moved_by_template(c));
    /* [dcl.fct.def.default]/2: one explicitly defaulted has the access
       of its declaration */
    if (move)
        f.access = entity_table[c].details().defaulted_move_access;
    else
        f.access = entity_table[c].details().defaulted_copy_access;
    f.linkage_of_name = entity_table[c].linkage_of_name;
    EntityIndex head = entity_table.find(c, name);
    if (head && entity_table[head].kind == Entity::Kind::None &&
        entity_table[head].enclosing == c &&
        member_function_template_of(head)) {
        /* [temp.mem]/2: member function templates of the name are
           overloaded with it: it heads the name's chain and keeps their
           held name (as a declared one does, class-specifier.cpp) */
        entity_table.set(entity_table[e], &EntityDetails::member_templates,
                         head);
        entity_table.bind(c, name, e);
        return;
    }
    if (!head || entity_table[head].enclosing != c) {
        entity_table.set(entity_table[e], &EntityDetails::next_overload, head);
        entity_table.bind(c, name, e);
        return;
    }
    /* last of the class's own chain, before a base's functions */
    EntityIndex last = head;
    while (entity_table[last].details().next_overload &&
           entity_table[entity_table[last].details().next_overload].enclosing ==
               c)
        last = entity_table[last].details().next_overload;
    entity_table.set(entity_table[e], &EntityDetails::next_overload,
                     entity_table[last].details().next_overload);
    entity_table.set(entity_table[last], &EntityDetails::next_overload, e);
}

/*
 * [class.copy.assign]/2, /3, /7: the implicitly-declared assignment
 * operators of class c, when they are not trivial; trivial ones too when
 * one is defaulted protected or private ([dcl.fct.def.default]/2: it has
 * the access of its declaration) or a subobject's trivial one is not for
 * every use (/7 may delete c's), or named: operator= is written
 * (named_assignment_operators).
 */
AnalysisResult SemanticAnalysis::implicit_assignments(EntityIndex c, bool named)
{
    const Entity x = entity_table[c];
    if (x.union_ || x.kind != Entity::Kind::ClassType)
        return AnalysisResult::WellFormed;
    /* C++03 has no deleted functions or move assignment: the copy one
       alone, the same where it can be defined */
    bool cxx03 = !tokens.files.behavior.has(LanguageFeature::RvalueReferences);
    bool restricted = named ||
                      x.details().defaulted_copy_access != Access::Public ||
                      x.details().defaulted_move_access != Access::Public;
    OwnedArray<EntityIndex> subobjects;
    subobject_classes(c, subobjects);
    for (EntityIndex k : subobjects)
        if (entity_table[k].kind == Entity::Kind::ClassType &&
            restricted_trivial_assignment(k))
            restricted = true;
    if (!restricted && !assignment_not_trivial(c))
        return AnalysisResult::WellFormed;
    uint32_t name = operator_name(PreprocessingOpOrPunc::Equal);
    EntityIndex head = entity_table.find(c, name);
    /* a base's operator= inherited, not brought in by a using-declaration
       (those are hidden or overloaded by the implicit ones,
       [namespace.udecl]/15) */
    if (head && entity_table[head].enclosing != c &&
        !entity_table.bound_by_using(c, name))
        return AnalysisResult::WellFormed;
    bool user_copy = false, user_move = false;
    for (EntityIndex f = head; f && entity_table[f].enclosing == c;
         f = entity_table[f].details().next_overload) {
        if (entity_table[f].implicit || entity_table[f].constraint_unsatisfied)
            continue;
        if (copy_assignment_operator(f, c))
            user_copy = true;
        else if (move_assignment_operator(f, c))
            user_move = true;
    }
    /* [class.copy.assign]/1: a user-declared copy assignment operator;
       none is implicitly declared, nor a move one (/3.3), but one declared
       defaulted ([dcl.fct.def.default]/5: "explicitly-defaulted functions
       ... are collectively called defaulted functions"; its definition is
       the implicit one's, /3) */
    if (user_copy && !x.defaulted_move_assignment)
        return AnalysisResult::WellFormed;
    bool defaulted_copy = x.defaulted_copy_assignment;
    bool defaulted_move = x.defaulted_move_assignment;
    /* [class.dtor]/4 (an implicit destructor is no user-declared one) */
    bool user_destructor = x.details().destructor &&
                           !entity_table[x.details().destructor].implicit;
    bool user_copy_constructor =
        declares_copy_constructor(c) || x.defaulted_copy_constructor;
    /* ([ext.clang] before C++11 the move members, && an extension, delete
       no copy member) */
    bool user_move_constructor = !cxx03 && (x.defaulted_move_constructor ||
                                            user_declares_move_constructor(c));
    /* [class.copy.assign]/2, /3: beside a user-declared move assignment
       operator and no copy one, the implicit copy one is deleted and no move
       one is declared, whatever the subobjects are */
    if (user_move && !user_copy && !defaulted_copy && !defaulted_move &&
        !cxx03) {
        declare_implicit_assignment(c, ImplicitMember::CopyAssignment, true,
                                    false);
        return AnalysisResult::WellFormed;
    }
    /* the subobjects' assignments: the direct bases' (a virtual one's
       too) and the members' ([class.copy.assign]/12) */
    OwnedArray<EntityIndex> order;
    assignment_order(c, order);
    bool copy_deleted = false, move_deleted = false;
    bool copy_non_throwing = true, move_non_throwing = true;
    bool nonconst_form = copy_assignment_needs_non_const(c);
    bool copy_unknown = false;
    for (EntityIndex e : order) {
        QualifiedType t = entity_table[e].type;
        const struct Type &r = type_table[t.unqualified()];
        if (r.kind == Type::Kind::LvalueReference ||
            r.kind == Type::Kind::RvalueReference ||
            cv_of(type_table, t).has(cv_const)) {
            /* /7: a member of reference type or of const type */
            copy_deleted = true;
            move_deleted = true;
            continue;
        }
        EntityIndex k = element_class(t);
        if (!k)
            continue;
        if (r.kind == Type::Kind::Array && !assigned_bitwise(k) &&
            type_table[r.operand.unqualified()].kind != Type::Kind::ClassType)
            /* an array of arrays, element by element: not analysed */
            return AnalysisResult::WellFormed;
        AssignmentUse copying =
            subobject_assignment(k, c, false, copy_non_throwing, nonconst_form);
        AssignmentUse moving = copying;
        if (!cxx03)
            moving = subobject_assignment(k, c, true, move_non_throwing,
                                          nonconst_form);
        if (copying == AssignmentUse::Unknown &&
            moving != AssignmentUse::Unknown && !user_copy) {
            /* (a template may copy it, unique_ptr's: the move one is
               declared without the copy one) */
            copy_unknown = true;
        } else if (copying == AssignmentUse::Unknown ||
                   moving == AssignmentUse::Unknown) {
            /* (the defaulted move assignment beside a user-declared copy
               one is declared all the same: else the copy one, deleted,
               would be chosen; a body that cannot be formed leaves it
               undefined, implicit_assignment_definitions) */
            if (user_copy && !user_move && moving != AssignmentUse::Deleted)
                declare_implicit_assignment(c, ImplicitMember::MoveAssignment,
                                            false, false);
            return AnalysisResult::WellFormed;
        }
        if (copying == AssignmentUse::Deleted)
            copy_deleted = true;
        if (moving == AssignmentUse::Deleted)
            move_deleted = true;
    }
    /* (beside names a using-declaration brought in, a copy operator not
       followed would leave the class with none: nothing is declared) */
    if (copy_unknown && entity_table.bound_by_using(c, name))
        return AnalysisResult::WellFormed;
    /* /2: a declared move constructor or move assignment operator makes the
       implicit copy assignment operator deleted, unless it is defaulted */
    if (!defaulted_copy && !cxx03 &&
        (user_move_constructor || user_move || defaulted_move))
        copy_deleted = true;
    if (user_copy) {
        /* (only the defaulted move assignment operator: /7 deletes it as
           an implicit one would be, and overload resolution ignores it) */
        if (!user_move && !move_deleted)
            declare_implicit_assignment(c, ImplicitMember::MoveAssignment,
                                        false, move_non_throwing);
        return AnalysisResult::WellFormed;
    }
    /* (before C++11 one that cannot be defined is an error where it is
       used, reported at the class, which is not analysed: nothing is
       declared) */
    if (cxx03) {
        if (!copy_unknown && !copy_deleted)
            declare_implicit_assignment(c, ImplicitMember::CopyAssignment,
                                        false, copy_non_throwing,
                                        nonconst_form);
        return AnalysisResult::WellFormed;
    }
    if (!copy_unknown || copy_deleted)
        declare_implicit_assignment(c, ImplicitMember::CopyAssignment,
                                    copy_deleted, copy_non_throwing,
                                    nonconst_form);
    /* /3: the move assignment operator; /7: "A defaulted move assignment
       operator that is defined as deleted is ignored by overload
       resolution" */
    bool declare_move = !user_move && !move_deleted;
    if (!defaulted_move && (user_copy_constructor || user_move_constructor ||
                            defaulted_copy || user_destructor))
        declare_move = false;
    if (declare_move)
        declare_implicit_assignment(c, ImplicitMember::MoveAssignment, false,
                                    move_non_throwing);
    return AnalysisResult::WellFormed;
}

/*
 * [class.copy.assign]/2: class c has an implicitly-declared copy assignment
 * operator for lookup to find where operator= is named (x.operator=(y),
 * B::operator=(y)); a trivial one is an entity only from here on, defined
 * as at the class's end.  at: where it is named.
 */
AnalysisResult SemanticAnalysis::named_assignment_operators(EntityIndex c,
                                                            SyntaxRef at)
{
    require_complete(c);
    const Entity &x = entity_table[c];
    if (x.kind != Entity::Kind::ClassType || !x.details().size ||
        assignment_not_trivial(c))
        return AnalysisResult::WellFormed;
    uint32_t name = operator_name(PreprocessingOpOrPunc::Equal);
    for (EntityIndex f = entity_table.find(c, name);
         f && entity_table[f].enclosing == c;
         f = entity_table[f].details().next_overload)
        if (entity_table[f].implicit)
            return AnalysisResult::WellFormed;
    VTRY(declared, implicit_assignments(c, true));
    /* the enclosing function's state kept aside, as for a lambda's body */
    FunctionContext enclosing_function = std::move(function_state);
    function_state = FunctionContext();
    OwnedArray<EntityIndex> enclosing_block_variables =
        static_cast<OwnedArray<EntityIndex> &&>(block_variables);
    block_variables = OwnedArray<EntityIndex>();
    ScopedValue in_scope(current_scope);
    ScopedValue in_declaration(current_declaration);
    AnalysisResult r = implicit_assignment_definitions(c, at);
    function_state = std::move(enclosing_function);
    block_variables =
        static_cast<OwnedArray<EntityIndex> &&>(enclosing_block_variables);
    return r;
}

/*
 * The bodies of class c's implicitly-declared assignment operators
 * ([class.copy.assign]/12, /13): each base and member of *this assigned
 * from the corresponding one of the source, then return *this.
 */
AnalysisResult SemanticAnalysis::implicit_assignment_definitions(EntityIndex c,
                                                                 SyntaxRef n)
{
    uint32_t name = operator_name(PreprocessingOpOrPunc::Equal);
    OwnedArray<EntityIndex> operators;
    for (EntityIndex f = entity_table.find(c, name);
         f && entity_table[f].enclosing == c;
         f = entity_table[f].details().next_overload)
        if (entity_table[f].implicit && !entity_table[f].deleted)
            operators.append(f);
    QualifiedType self =
        QualifiedType::make(entity_table[c].type.unqualified(), cv_none);
    QualifiedType returns =
        QualifiedType::make(type_table.lvalue_reference_to(self), cv_none);
    for (EntityIndex f : operators) {
        size_t before = unsupported.size();
        AnalysisResult r = AnalysisResult::WellFormed;
        {
            /* a body that fails is no error of the class: the operator
               may never be used ([temp.inst]/4's instantiated members
               are treated the same, instantiated_member_body) */
            DiagnosticsSuppressed hush(diagnostics);
            /* [class.copy.assign]/12: defined when odr-used: what its body
               needs waits for its use (as constructor.cpp's defaulted
               members) */
            ScopedValue<EntityIndex> deferring(needs_deferred_by,
                                               needs_deferred_by);
            if (!entity_table[f].member_definition_needed)
                needs_deferred_by = f;
            r = implicit_assignment_body(c, n, f, returns);
        }
        if (r == AnalysisResult::WellFormed)
            continue;
        /* [class.copy.assign]/7: an assignment operator that would be
           ill-formed is defined as deleted, an error only where it is used;
           what analysis does not follow is left undefined, and a use of it
           is a refusal (lowering), never code without what the body did */
        if (r == AnalysisResult::IllFormed || unsupported.size() <= before)
            /* the refusal is recorded in unsupported and moved to body_failures below */
            (void)not_supported_because(n, "class.copy.assign",
                                        "an implicit assignment operator whose "
                                        "definition could not be formed");
        entity_table[f].defined = false;
        body_failures.append(unsupported[before]);
        entity_table.set(entity_table[f], &EntityDetails::unsupported_body,
                         body_failures.size());
        unsupported.resize(before);
    }
    return AnalysisResult::WellFormed;
}

/* [class.copy.assign]/12: "the direct base classes of X are assigned
   first, in the order of their declaration in the base-specifier-list,
   and then the immediate non-static data members of X are assigned, in
   the order in which they were declared" (a virtual base by each class
   that names it: "It is unspecified whether subobjects representing
   virtual base classes are assigned more than once") */
void SemanticAnalysis::assignment_order(EntityIndex c,
                                        OwnedArray<EntityIndex> &order) const
{
    const Entity &x = entity_table[c];
    for (EntityIndex base_index : bases_of(x))
        order.append(base_index);
    for (EntityIndex member_index : members_of(x))
        if (!entity_table[member_index].base_subobject)
            order.append(member_index);
}

/*
 * [dcl.fct.def.default]/5: a copy or move assignment operator f defaulted
 * after its first declaration (X& X::operator=(const X&) = default; outside
 * the class) is user-provided; its definition n is the implicit one's
 * ([class.copy.assign]/12).
 */
AnalysisResult SemanticAnalysis::defaulted_assignment_definition(SyntaxRef n,
                                                                 EntityIndex f)
{
    EntityIndex c = entity_table[f].enclosing;
    if (entity_table[c].kind != Entity::Kind::ClassType ||
        (!copy_assignment_operator(f, c) && !move_assignment_operator(f, c)))
        return not_supported_because(
            n, "dcl.fct.def.default",
            "an out-of-class default of a function that is no copy or move "
            "assignment operator");
    if (entity_table[c].union_)
        return not_supported_because(n, "class.copy.assign",
                                     "a defaulted assignment of a union");
    /* [dcl.fct.def.default]/2: of the implicit declaration's type */
    if (entity_table[f].member_cv.any(cv_const | cv_volatile))
        return ill_formed(n,
                          "an explicitly-defaulted assignment operator "
                          "cannot have cv-qualifiers",
                          "dcl.fct.def.default");
    QualifiedType returns =
        QualifiedType::make(type_table.lvalue_reference_to(QualifiedType::make(
                                entity_table[c].type.unqualified(), cv_none)),
                            cv_none);
    QualifiedType declared = QualifiedType::make(
        type_table[entity_table[f].type.unqualified()].operand.unqualified(),
        cv_none);
    if (!(declared == returns))
        return not_supported_because(
            n, "dcl.fct.def.default",
            "a defaulted assignment whose return type is not X&");
    /* [class.copy.assign]/7: one that would be deleted (a subobject of
       reference or const type, a subobject's operator= deleted or
       inaccessible from it) is ill-formed when defaulted after its first
       declaration ([dcl.fct.def.default]/5, C++03's access errors in the
       implicit definition) */
    bool move = move_assignment_operator(f, c);
    bool non_throwing = true;
    bool nonconst_form = false;
    OwnedArray<EntityIndex> subobjects;
    assignment_order(c, subobjects);
    for (EntityIndex e : subobjects) {
        QualifiedType t = entity_table[e].type;
        const struct Type &r = type_table[t.unqualified()];
        if (r.kind == Type::Kind::LvalueReference ||
            r.kind == Type::Kind::RvalueReference ||
            cv_of(type_table, t).has(cv_const))
            return ill_formed(n,
                              "a defaulted assignment operator of a class "
                              "with a member of reference or const type is "
                              "deleted",
                              "class.copy.assign");
        EntityIndex k = element_class(t);
        if (!k)
            continue;
        AssignmentUse use =
            subobject_assignment(k, c, move, non_throwing, nonconst_form);
        if (use == AssignmentUse::Deleted)
            return ill_formed(n,
                              "a defaulted assignment operator whose "
                              "subobject's assignment is deleted or "
                              "inaccessible is deleted",
                              "class.copy.assign");
        if (use == AssignmentUse::Unknown)
            return not_supported_because(
                n, "class.copy.assign",
                "a defaulted assignment whose subobject's assignment is not "
                "analysed");
    }
    return implicit_assignment_body(c, n, f, returns);
}

/* the body of implicit assignment operator f of class c: each subobject
   assigned, then return *this */
AnalysisResult SemanticAnalysis::implicit_assignment_body(EntityIndex c,
                                                          SyntaxRef n,
                                                          EntityIndex f,
                                                          QualifiedType returns)
{
    TokenIndex at = n.first_token();
    QualifiedType self =
        QualifiedType::make(entity_table[c].type.unqualified(), cv_none);
    SynthesizedFunction sf;
    begin_synthesized(
        sf, f, returns,
        QualifiedType::make(type_table.pointer_to(self), cv_none));
    QualifiedType parameter =
        type_table.parameters(entity_table[f].type.unqualified())[0];
    EntityIndex source = synthesized_variable(sf, parameter, true);
    /* ([impl.clang] before C++11 the subobjects are copied, as
       subobject_assignment has it) */
    bool move = type_table[parameter.unqualified()].kind ==
                    Type::Kind::RvalueReference &&
                tokens.files.behavior.has(LanguageFeature::RvalueReferences);
    OwnedArray<SemanticIndex> statements;
    AnalysisResult r = implicit_assignment(c, n, source, move, statements);
    if (r == AnalysisResult::WellFormed) {
        /* return *this; */
        ExpressionMeaning object;
        r = this_object(at, object);
        InitializedValue value;
        if (r == AnalysisResult::WellFormed)
            r = initialize_with(n, object, returns, InitForm::Copy).into(value);
        if (r == AnalysisResult::WellFormed)
            statements.append(statement_node(
                SemanticNode::Kind::ReturnStatement, at, value.node));
    }
    finish_synthesized(sf, n, at, block_statement(at, statements));
    return r;
}

AnalysisResult
SemanticAnalysis::implicit_assignment(EntityIndex c, SyntaxRef n,
                                      EntityIndex source, bool move,
                                      OwnedArray<SemanticIndex> &statements)
{
    TokenIndex at = n.first_token();
    OwnedArray<EntityIndex> order;
    assignment_order(c, order);
    for (EntityIndex e : order) {
        ExpressionMeaning from;
        from.category = ValueCategory::Lvalue;
        const struct Type &parameter =
            type_table[entity_table[source].type.unqualified()];
        from.type = parameter.operand;
        /* ([impl.clang] before C++11 a defaulted move assignment copies
           its subobjects by their copy assignment operators, chosen with
           no overload resolution: as from a const lvalue, which no member
           template's T&& binds better) */
        if (!move && parameter.kind == Type::Kind::RvalueReference)
            from.type = QualifiedType::make(from.type.unqualified(),
                                            from.type.cv() | cv_const);
        from.evaluation = Constness::NotConstant;
        from.node = expression_node(SemanticNode::Kind::Entity, from, at,
                                    source.index());
        AnalysisResult r = AnalysisResult::WellFormed;
        if (entity_table[e].base_subobject) {
            VTRY_SET(r, base_subobject_of(at, e, from));
        } else {
            VTRY_SET(r, member_access(at, e, from));
        }
        /* /13: "an xvalue referring to the parameter" for the move */
        if (move)
            from.category = ValueCategory::Xvalue;
        ExpressionMeaning object;
        VTRY_SET(r, subobject(at, e, object));
        QualifiedType type = entity_table[e].type;
        const struct Type &record = type_table[type.unqualified()];
        EntityIndex k = element_class(type);
        if (record.kind == Type::Kind::ClassType) {
            /* /13.1: as if by a call to operator= */
            if (assigned_bitwise(k) && empty_class(k))
                /* no bytes */
                continue;
            ExpressionMeaning result;
            entity_table[k].assigned_by_implicit = true;
            r = assignment_of(n, at, PreprocessingOpOrPunc::Equal,
                              SyntaxElement(), SyntaxElement(), object, from,
                              result);
            entity_table[k].assigned_by_implicit = false;
            if (r != AnalysisResult::WellFormed)
                return r;
            /* the subobject's own operator=, as a qualified call: a
               virtual one is not dispatched to the complete object's
               overrider ([class.virtual]/16; [impl.clang], as clang and
               GCC define it) */
            if (semantics[result.node].kind == SemanticNode::Kind::Call)
                result.node =
                    semantics.with(result.node, [&](SemanticNode &changed) {
                        changed.edit<SemanticNode::Kind::Call>()
                            .set_virtual_call(false);
                    });
            statements.append(statement_node(
                SemanticNode::Kind::ExpressionStatement, at, result.node));
            continue;
        }
        uint64_t bound = 0;
        QualifiedType et;
        if (flattened_array(type, bound, et) &&
            type_table[et.unqualified()].kind == Type::Kind::ClassType &&
            !assigned_bitwise(k)) {
            /* [class.copy.assign]/13.2: "if the subobject is an array, each
               element is assigned, in the manner appropriate to the element
               type"; an array of arrays' elements as one sequence */
            QualifiedType from_et =
                QualifiedType::make(et.unqualified(), et.cv() | from.type.cv());
            ValueCategory source_category = ValueCategory::Lvalue;
            if (move)
                source_category = ValueCategory::Xvalue;
            ExpressionMeaning to_element = array_element_at_index(
                at, object.node, et, ValueCategory::Lvalue);
            ExpressionMeaning from_element =
                array_element_at_index(at, from.node, from_et, source_category);
            ExpressionMeaning result;
            VTRY_SET(r, assignment_of(n, at, PreprocessingOpOrPunc::Equal,
                                      SyntaxElement(), SyntaxElement(),
                                      to_element, from_element, result));
            statements.append(array_loop_statement(
                at, bound, false,
                statement_node(SemanticNode::Kind::ExpressionStatement, at,
                               result.node)));
            continue;
        }
        if (k && !assigned_bitwise(k))
            return not_supported_because(
                n, "class.copy.assign",
                "an implicit assignment of a non-class member or array that is "
                "not assigned bytewise");
        /* /13.2, /13.3: an array of bytewise-assigned elements, or the
           scalar, as by the built-in assignment */
        VTRY_SET(r, operand_value(n, from));
        statements.append(subobject_store(object, type, at, from.node));
    }
    return AnalysisResult::WellFormed;
}

} // namespace cplusplus
