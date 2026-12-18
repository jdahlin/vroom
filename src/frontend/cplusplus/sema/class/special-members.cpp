/*
 * special-members.cpp: the special member functions ([special]) a class's
 * own ones call: which function overload resolution chooses for a subobject
 * (choose_special_member), and from that whether an implicitly-declared or
 * defaulted member of the class is deleted, trivial or non-throwing
 * (judge_special_member).  [impl.clang] as clang's LookupSpecialMember and
 * ShouldDeleteSpecialMember: the question is always asked of overload
 * resolution, never of the subobject class's declarations.
 */
#include "../../cplusplus-internal.h"
#include "frontend/cplusplus/sema.h"
#include "frontend/cplusplus/sema/class.h"

namespace cplusplus
{

/* class c's constructors of both chains, the trivial and deleted ones that
   nothing calls included */
void SemanticAnalysis::every_constructor(sema::Class c,
                                         OwnedArray<sema::Function> &out) const
{
    for (sema::Function ctor : c.constructors(*this))
        out.append(ctor);
    for (EntityIndex f = entity_table[c].details().first_uncalled_constructor;
         f; f = entity_table[f].details().next_constructor)
        if (Optional<sema::Function> function = as_function(f))
            out.append(function.value());
}

/* whether f, a constructor or an operator= of class c, is its special
   member of that kind: a default constructor ([class.default.ctor]/1), a
   copy or move constructor ([class.copy.ctor]/1, /2) or assignment operator
   ([class.copy.assign]/1, /3).  An inherited constructor is none */
bool SemanticAnalysis::is_special_member(sema::Class c, sema::Declared f,
                                         ImplicitMember kind) const
{
    switch (kind) {
    case ImplicitMember::CopyAssignment:
        return copy_assignment_operator(f, c);
    case ImplicitMember::MoveAssignment:
        return move_assignment_operator(f, c);
    case ImplicitMember::DefaultConstructor:
        return !entity_table[f].details().inherited_constructor &&
               signature(f).parameter_count() ==
                   function_of(f).trailing_default_arguments(*this);
    case ImplicitMember::CopyConstructor:
    case ImplicitMember::MoveConstructor:
        return !entity_table[f].details().inherited_constructor &&
               copy_or_move_constructor(c, function_of(f)) &&
               function_of(f).first_parameter_rvalue_reference(*this) ==
                   (kind == ImplicitMember::MoveConstructor);
    case ImplicitMember::Destructor:
        break;
    }
    return false;
}

/* class c's own special members of that kind */
void SemanticAnalysis::declared_special_members(
    sema::Class c, ImplicitMember kind, OwnedArray<sema::Function> &out) const
{
    OwnedArray<sema::Function> declared;
    if (assigns(kind)) {
        uint32_t name = operator_name(PreprocessingOpOrPunc::Equal);
        for (EntityIndex f = entity_table.find(c, name);
             f && entity_table[f].enclosing == c;
             f = entity_table[f].details().next_overload)
            if (Optional<sema::Function> function = as_function(f))
                declared.append(function.value());
    } else {
        every_constructor(c, declared);
    }
    for (sema::Function f : declared)
        if (is_special_member(c, declared_of(f), kind))
            out.append(f);
}

/* ... that take part in overload resolution: not one whose constraints are
   not satisfied, nor a defaulted move one that is deleted
   ([over.match.funcs]/8) */
void SemanticAnalysis::special_members(sema::Class c, ImplicitMember kind,
                                       OwnedArray<sema::Function> &out) const
{
    OwnedArray<sema::Function> declared;
    declared_special_members(c, kind, declared);
    for (sema::Function f : declared)
        if (!entity_table[f].constraint_unsatisfied &&
            !ignored_by_overload_resolution(function_of(f)))
            out.append(f);
}

/* [over.match.funcs]/8: "A defaulted move special member function that is
   defined as deleted is excluded from the set of candidate functions in all
   contexts" */
bool SemanticAnalysis::ignored_by_overload_resolution(sema::Function f) const
{
    const Entity &x = entity_table[f];
    return x.implicit && x.deleted &&
           (is_special_member(class_of(x.enclosing), f,
                              ImplicitMember::MoveConstructor) ||
            is_special_member(class_of(x.enclosing), f,
                              ImplicitMember::MoveAssignment));
}

/* [special]/6: of the special member functions with one signature only the
   most constrained are eligible ([over.match.best]/2.7 never selects the
   others): the rest are marked as if not satisfied */
void SemanticAnalysis::keep_most_constrained(
    const OwnedArray<sema::Function> &functions)
{
    for (sema::Function f : functions)
        for (sema::Function o : functions) {
            const Entity &x = entity_table[f];
            const Entity &y = entity_table[o];
            if (o != f && y.trailing_requires && !y.constraint_unsatisfied &&
                x.same_qualifiers(y) &&
                same_parameters(type_table, x.type.unqualified(),
                                y.type.unqualified()) &&
                (!x.trailing_requires ||
                 member_constraint_order(function_of(o), function_of(f)) > 0))
                entity_table[f].constraint_unsatisfied = true;
        }
}

/* [over.match.funcs]/8: f, when it is ignored, leaves an unconstrained one of
   its signature that keep_most_constrained took out a candidate again */
void SemanticAnalysis::yield_if_ignored(
    sema::Function f, const OwnedArray<sema::Function> &functions)
{
    if (!entity_table[f].trailing_requires ||
        !ignored_by_overload_resolution(f))
        return;
    for (sema::Function o : functions) {
        Entity &x = entity_table[o];
        if (!x.trailing_requires && !x.implicit &&
            x.same_qualifiers(entity_table[f]) &&
            same_parameters(type_table, x.type.unqualified(),
                            entity_table[f].type.unqualified()))
            x.constraint_unsatisfied = false;
    }
}

/* class c's special member of that kind as the program declared it, defaulted
   or not; 0 for none */
Optional<sema::Function>
SemanticAnalysis::user_declared_member(sema::Class c, ImplicitMember kind) const
{
    OwnedArray<sema::Function> members;
    declared_special_members(c, kind, members);
    Optional<sema::Function> found;
    /* (one whose constraints are not satisfied is declared too) */
    for (sema::Function f : members)
        if ((!entity_table[f].implicit || entity_table[f].defaulted) &&
            (!found || (entity_table[found.value()].constraint_unsatisfied &&
                        !entity_table[f].constraint_unsatisfied)))
            found = f;
    return found;
}

/* whether class c declares a copy assignment operator neither defaulted nor
   deleted there ([dcl.fct.def.default]/5) */
bool SemanticAnalysis::user_provided_copy_assignment(sema::Class c) const
{
    OwnedArray<sema::Function> operators;
    special_members(c, ImplicitMember::CopyAssignment, operators);
    bool provided = false;
    for (sema::Function f : operators)
        if (!entity_table[f].implicit)
            provided |= !function_of(f).deleted_as_declared(*this);
    return provided;
}

/* whether class c has a move constructor, implicit or not, that overload
   resolution considers */
bool SemanticAnalysis::declares_move_constructor(sema::Class c) const
{
    OwnedArray<sema::Function> members;
    special_members(c, ImplicitMember::MoveConstructor, members);
    return !members.empty();
}

/* whether class c's default constructor is declared explicit */
bool SemanticAnalysis::explicit_default_constructor(sema::Class c) const
{
    OwnedArray<sema::Function> members;
    special_members(c, ImplicitMember::DefaultConstructor, members);
    return !members.empty() && entity_table[members[0]].explicit_;
}

/* ... as X(...) = default or X& operator=(...) = default on its first
   declaration */
bool SemanticAnalysis::defaults_member(sema::Class c, ImplicitMember kind) const
{
    Optional<sema::Function> f = user_declared_member(c, kind);
    return f && entity_table[f.value()].defaulted;
}

/* whether class c, whose definition is complete, has no entity for its
   special members of that kind: all implicit, trivial and usable */
bool SemanticAnalysis::bytewise_member(sema::Class c, ImplicitMember kind) const
{
    if (assigns(kind))
        return entity_table[c].bytewise_assignment;
    return entity_table[c].bytewise_construction;
}

/* [class.copy.ctor]/7, [class.copy.assign]/2: whether class c's copy
   constructor or assignment (kind) takes a const source: its implicit one's
   parameter is const X& when each subobject's does */
bool SemanticAnalysis::copies_from_const(sema::Class c,
                                         ImplicitMember kind) const
{
    if (bytewise_member(c, kind))
        return true;
    OwnedArray<sema::Function> members;
    special_members(c, kind, members);
    bool takes_const = false;
    for (sema::Function f : members) {
        QualifiedType p = signature(f).parameters()[0];
        const struct Type &r = type_table[p.unqualified()];
        takes_const |= r.kind != Type::Kind::LvalueReference ||
                       r.operand.cv().has(cv_const);
    }
    return takes_const;
}

/* ... whether each subobject's class of c does */
bool SemanticAnalysis::subobjects_copy_from_const(sema::Class c,
                                                  ImplicitMember kind) const
{
    OwnedArray<sema::Class> classes;
    subobject_classes(c, classes);
    bool from_const = true;
    for (sema::Class k : classes)
        from_const &= copies_from_const(k, kind);
    return from_const;
}

/* [class.copy.ctor]/8: whether class c has a user-declared destructor,
   ~X() = default included */
bool SemanticAnalysis::user_declared_destructor(sema::Class c) const
{
    Optional<sema::Function> f = destructor_of(c);
    return f && (!entity_table[f].implicit || entity_table[f].defaulted);
}

bool SemanticAnalysis::assigns(ImplicitMember kind)
{
    return kind == ImplicitMember::CopyAssignment ||
           kind == ImplicitMember::MoveAssignment;
}

/* the copy member that a class without a move one uses in its place */
SemanticAnalysis::ImplicitMember SemanticAnalysis::copying(ImplicitMember kind)
{
    if (kind == ImplicitMember::MoveConstructor)
        return ImplicitMember::CopyConstructor;
    if (kind == ImplicitMember::MoveAssignment)
        return ImplicitMember::CopyAssignment;
    return kind;
}

/* whether the special members of that kind that class c has (where it has no
   move one, its copy ones) are trivial, a deleted one as it would be */
bool SemanticAnalysis::trivially_declared(sema::Class c, ImplicitMember kind,
                                          bool usable) const
{
    OwnedArray<sema::Function> members;
    special_members(c, kind, members);
    if (members.empty())
        special_members(c, copying(kind), members);
    bool trivial = !members.empty() || bytewise_member(c, kind);
    for (sema::Function f : members)
        trivial &=
            entity_table[f].trivial && !(usable && entity_table[f].deleted);
    return trivial;
}

/* ... trivial and not deleted */
bool SemanticAnalysis::trivial_member(sema::Class c, ImplicitMember kind) const
{
    return trivially_declared(c, kind, true);
}

/*
 * What overload resolution chooses to construct an object of class type
 * `type`, or to assign to one, from nothing or from a source of it with the
 * qualifiers source_cv as well, an lvalue for a copy and an xvalue for a
 * move ([over.match.funcs]): the construction or assignment itself, analysed as an
 * unevaluated operand and taken back.
 */
SemanticAnalysis::SpecialMemberChoice
SemanticAnalysis::try_special_member(QualifiedType type, ImplicitMember kind,
                                     Qualifiers source_cv)
{
    SpecialMemberChoice choice;
    SyntaxRef n = current_declaration;
    ScopedValue unevaluated_operand(unevaluated, unevaluated + 1);
    ScopedValue trial(substituting, substituting + 1);
    DiagnosticsSuppressed hush(diagnostics);
    size_t unsupported_before = unsupported.size();
    SubstitutionMark mark = mark_substitution();
    ExpressionMeaning object, source;
    object.type = type;
    object.category = ValueCategory::Lvalue;
    object.evaluation = Constness::NotConstant;
    object.node =
        expression_node(SemanticNode::Kind::Constant, object, n.first_token());
    source = object;
    source.type =
        QualifiedType::make(type.unqualified(), type.cv() | source_cv);
    if (kind == ImplicitMember::MoveConstructor ||
        kind == ImplicitMember::MoveAssignment)
        source.category = ValueCategory::Xvalue;
    source.node =
        expression_node(SemanticNode::Kind::Constant, source, n.first_token());
    AnalysisResult r = AnalysisResult::WellFormed;
    SemanticIndex made;
    if (assigns(kind)) {
        ExpressionMeaning result;
        r = assignment_of(n, n.first_token(), PreprocessingOpOrPunc::Equal,
                          SyntaxElement(), SyntaxElement(), object, source,
                          result);
        made = result.node;
    } else {
        OwnedArray<ExpressionMeaning> arguments;
        if (kind != ImplicitMember::DefaultConstructor)
            arguments.append(source);
        InitializedValue value;
        r = construct(n, type, arguments, {}, value);
        made = value.node;
    }
    if (r == AnalysisResult::WellFormed) {
        choice.use = SpecialMemberChoice::Use::Usable;
        choice.trivial = operation_triviality(made) == Triviality::Trivial;
        bool throwing = false;
        if (!exceptions_unasked)
            choice.non_throwing = potentially_throwing(n, made, throwing) ==
                                      AnalysisResult::WellFormed &&
                                  !throwing;
    } else if (r == AnalysisResult::IllFormed) {
        choice.use = SpecialMemberChoice::Use::Deleted;
    }
    unsupported.resize(unsupported_before);
    static_cast<void>(undo_substitution(mark));
    return choice;
}

/* [class.copy.assign]/7.4: what overload resolution, "as applied to find M's
   corresponding assignment operator", chooses for subobject e of class c, in
   c's context, from a source with the qualifiers source_cv */
SemanticAnalysis::SpecialMemberChoice SemanticAnalysis::choose_special_member(
    sema::Class c, sema::Field e, ImplicitMember kind, Qualifiers source_cv)
{
    const Entity &subobject = entity_table[e];
    Optional<sema::Class> k = element_class(subobject.type);
    QualifiedType type =
        QualifiedType::make(entity_table[k.value()].type.unqualified(),
                            cv_of(type_table, subobject.type));
    Qualifiers refused = cv_volatile;
    if (assigns(kind))
        refused = cv_const | cv_volatile;
    if (bytewise_member(k.value(), kind) && !(type.cv() & refused))
        return {.use = SpecialMemberChoice::Use::Usable,
                .trivial = true,
                .non_throwing = true};
    /* [dcl.stc]/9: a mutable member of a const object is not const */
    if (subobject.mutable_member)
        source_cv = source_cv.without(cv_const);
    /* [impl.clang] before C++11 a defaulted move one copies the subobjects */
    if (!tokens.files.behavior.has(LanguageFeature::RvalueReferences)) {
        kind = copying(kind);
        /* (a use would report the error at e's class) */
        OwnedArray<sema::Function> members;
        const sema::Class k_class = k.value();
        special_members(k_class, kind, members);
        for (sema::Function f : members)
            if (entity_table[f].implicit && entity_table[f].deleted)
                return {.use = SpecialMemberChoice::Use::Deleted,
                        .trivial = trivially_declared(k_class, kind)};
    }
    /* [class.access]: c's context alone, not the friendships of whatever
       happens to ask (std::variant used in a friend of its alternative) */
    ScopedValue<Optional<sema::Class>> in_class(defining_class, c);
    ScopedValue<sema::Scope> scope(current_scope, c.scope(*this));
    ScopedValue<Optional<sema::Scope>> names(access_class, c.scope(*this));
    ScopedValue<Optional<sema::Function>> argument(default_argument_function,
                                                   {});
    ScopedValue<bool> outside_body(function_state.active, false);
    ScopedValue<bool> of_base(special_member_of_base, subobject.base_subobject);
    ScopedValue<bool> base(constructing_base, subobject.base_subobject);
    SpecialMemberChoice choice = try_special_member(type, kind, source_cv);
    /* ([ext:clang_type_traits] a deleted member of e's class is as trivial as
       it would be) */
    if (choice.use == SpecialMemberChoice::Use::Deleted)
        choice.trivial = trivially_declared(k.value(), kind);
    return choice;
}

/*
 * [class.default.ctor]/2, /3, [class.copy.ctor]/10, /11,
 * [class.copy.assign]/7, /9: whether an implicitly-declared or defaulted
 * member of that kind of class c, whose source has the qualifiers source_cv,
 * is defined as deleted, trivial, and non-throwing ([except.spec]/8; its
 * default member initializers are not asked).  With inherited, a constructor
 * inherited from that base, which it initializes: the others "as if by a
 * defaulted default constructor" ([class.inhctor.init]/1).
 */
SemanticAnalysis::SpecialMemberJudgement
SemanticAnalysis::judge_special_member(sema::Class c, ImplicitMember kind,
                                       Qualifiers source_cv,
                                       Optional<sema::Field> inherited_field)
{
    EntityIndex inherited = index_of(inherited_field);
    /* (copies: a trial may make entities, which moves the table) */
    const bool union_ = c.is_union(*this);
    const bool defaults = kind == ImplicitMember::DefaultConstructor;
    SpecialMemberJudgement judged;
    /* "class X has no virtual functions and no virtual base classes" */
    judged.trivial =
        !c.dynamic(*this) && !entity_table[c].details().virtual_base_count;
    OwnedArray<sema::Field> order;
    if (assigns(kind))
        for (sema::Field e : c.direct_subobjects(*this))
            order.append(e);
    else
        construction_order(c, order);
    /* [class.default.ctor]/2.2: a default member initializer of a variant
       member is the one that runs */
    bool variant_initialized = false;
    for (sema::Field e : order)
        variant_initialized |=
            union_ && entity_table[e].details().default_initializer;
    Optional<const DynamicClass &> dynamic = c.dynamic_record(*this);
    const bool abstract = dynamic && dynamic->abstract;
    for (sema::Field e : order) {
        const Entity &member = entity_table[e];
        /* [special]/7 (CWG1658): an abstract class constructs no virtual
           base */
        if ((member.virtual_base && abstract && !assigns(kind)) ||
            (member.bit_field && !member.name) || e == inherited)
            continue;
        Optional<sema::Class> k = element_class(member.type);
        /* ([impl.clang] C++03: a zero-length array has nothing to copy) */
        if (!assigns(kind) &&
            !tokens.files.behavior.has(LanguageFeature::RvalueReferences) &&
            type_table[member.type.unqualified()].kind == Type::Kind::Array &&
            !size_of_type(member.type)) {
            judged.trivial &= !k || trivial_member(k.value(), kind);
            continue;
        }
        Type::Kind form = type_table[member.type.unqualified()].kind;
        const bool reference = form == Type::Kind::LvalueReference ||
                               form == Type::Kind::RvalueReference;
        const bool constant = cv_of(type_table, member.type).has(cv_const);
        const bool initialized =
            static_cast<bool>(member.details().default_initializer);
        if (defaults && (initialized || variant_initialized)) {
            /* [class.default.ctor]/3.2 */
            judged.trivial = false;
        } else if (defaults) {
            /* /2.3: "of reference type"; /2.4: "const-qualified type ...
               not const-default-constructible" */
            judged.deleted |=
                reference || (constant && !union_ &&
                              !(k && const_default_constructible(k.value())));
        } else if (assigns(kind)) {
            /* [class.copy.assign]/7.2, /7.3: "a non-static data member of
               const non-class type (or array thereof)", or "of reference
               type" */
            judged.deleted |= reference || (!k && constant);
        } else {
            /* [class.copy.ctor]/10.4 */
            judged.deleted |= kind == ImplicitMember::CopyConstructor &&
                              form == Type::Kind::RvalueReference;
        }
        if (!k)
            continue;
        /* "any potentially constructed subobject has a type with a
           destructor that is deleted or inaccessible" */
        if (!assigns(kind) && (destructor_deleted(k.value()) ||
                               subobject_destructor_inaccessible(c, k.value())))
            judged.deleted = true;
        if (defaults && (initialized || variant_initialized))
            continue;
        SpecialMemberChoice choice =
            choose_special_member(c, field_of(e), kind, source_cv);
        /* "a variant member with a non-trivial corresponding" member */
        if (choice.use == SpecialMemberChoice::Use::Deleted ||
            (union_ && !choice.trivial))
            judged.deleted = true;
        judged.trivial = judged.trivial && choice.trivial;
        judged.non_throwing = judged.non_throwing && choice.non_throwing;
    }
    return judged;
}

/* f, an implicitly-declared, defaulted or deleted special member of class c,
   is judged: trivial, deleted and, but for a default constructor
   (implicit_constructor_throws), non-throwing */
void SemanticAnalysis::judge_member(sema::Class c, sema::Function f,
                                    ImplicitMember kind)
{
    Qualifiers source_cv;
    if (kind != ImplicitMember::DefaultConstructor)
        source_cv =
            type_table[type_table
                           .parameters(entity_table[f].type.unqualified())[0]
                           .unqualified()]
                .operand.cv();
    /* ([except.spec]/13: a default constructor's is needed later, when the
       default member initializers it uses can be analysed) */
    ScopedValue<bool> unasked(exceptions_unasked,
                              kind == ImplicitMember::DefaultConstructor);
    SpecialMemberJudgement judged = judge_special_member(c, kind, source_cv);
    Entity &made = entity_table[f];
    made.trivial = judged.trivial;
    made.deleted = made.deleted || judged.deleted;
    /* (a trivial one copies bytes, with no call that says it throws) */
    if (made.trivial && made.exceptions.written &&
        made.exceptions.allows != ExceptionSpecification::Allowance::None)
        entity_table[c].defaulted_member_throws = true;
    if (kind == ImplicitMember::DefaultConstructor || made.exceptions.written ||
        !judged.non_throwing)
        return;
    made.exceptions.allows = ExceptionSpecification::Allowance::None;
    const struct Type &t = type_table[made.type.unqualified()];
    QualifiedType parameter = type_table.parameters(made.type.unqualified())[0];
    made.type = QualifiedType::make(
        type_table.function(t.operand, {&parameter, 1}, false, true,
                            t.function_cv, t.function_ref),
        cv_none);
}

} // namespace cplusplus
