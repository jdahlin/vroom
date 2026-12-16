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
 * trivial one copies the bytes.  They are declared here, as entities like the
 * implicit constructors (declare_implicit), and defined at the end of the class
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
 * [class.copy.assign]/2, /4: class c declares an assignment operator of that
 * kind, X& operator=(const X&) (from X& where its source has no const,
 * source_cv) or X& operator=(X&&), as the implicit one is: the last of c's
 * own, before a base's functions a using-declaration brought in.
 */
EntityIndex SemanticAnalysis::declare_assignment(EntityIndex c,
                                                 ImplicitMember kind,
                                                 Qualifiers source_cv)
{
    TypeIndex self = entity_table[c].type.unqualified();
    TypeIndex source =
        type_table.lvalue_reference_to(QualifiedType::make(self, source_cv));
    if (kind == ImplicitMember::MoveAssignment)
        source =
            type_table.rvalue_reference_to(QualifiedType::make(self, cv_none));
    QualifiedType parameter = QualifiedType::make(source, cv_none);
    QualifiedType result = QualifiedType::make(
        type_table.lvalue_reference_to(QualifiedType::make(self, cv_none)),
        cv_none);
    uint32_t name = operator_name(PreprocessingOpOrPunc::Equal);
    EntityIndex e = entity_table.make(Entity::Kind::Function, name, c);
    Entity &f = entity_table[e];
    f.type = QualifiedType::make(
        type_table.function(result, {&parameter, 1}, false), cv_none);
    f.nonstatic_member = true;
    f.operator_function = true;
    entity_table.set(f, &EntityDetails::implemented,
                     PreprocessingOpOrPunc::Equal);
    f.inline_ = true;
    f.defined = true;
    f.implicit = true;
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
        return e;
    }
    if (!head || entity_table[head].enclosing != c) {
        entity_table.set(entity_table[e], &EntityDetails::next_overload, head);
        entity_table.bind(c, name, e);
        return e;
    }
    EntityIndex last = head;
    while (entity_table[last].details().next_overload &&
           entity_table[entity_table[last].details().next_overload].enclosing ==
               c)
        last = entity_table[last].details().next_overload;
    entity_table.set(entity_table[e], &EntityDetails::next_overload,
                     entity_table[last].details().next_overload);
    entity_table.set(entity_table[last], &EntityDetails::next_overload, e);
    return e;
}

/* whether the implicit assignment of class c, which declares no operator=,
   or (constructs) its implicit constructors, where it declares none, copy the
   bytes or do nothing and can be used: no virtual function or base, no member
   of reference or const type or, constructed, with an initializer, and the
   same of each subobject's class.  Such a class needs no entity for them
   until one is named or overload resolution constructs it */
bool SemanticAnalysis::implicit_is_bytewise(EntityIndex c,
                                            bool constructs) const
{
    const Entity &x = entity_table[c];
    if (x.details().dynamic || x.details().virtual_base_count ||
        x.closure_assignment_deleted)
        return false;
    for (EntityIndex e : members_of(x)) {
        const Entity &m = entity_table[e];
        Type::Kind form = type_table[m.type.unqualified()].kind;
        if (form == Type::Kind::LvalueReference ||
            form == Type::Kind::RvalueReference ||
            (constructs && m.details().default_initializer) ||
            (cv_of(type_table, m.type).has(cv_const) &&
             !(m.bit_field && !m.name)))
            return false;
    }
    OwnedArray<EntityIndex> classes;
    subobject_classes(c, classes);
    bool bytewise = true;
    for (EntityIndex k : classes)
        if (constructs)
            bytewise &= entity_table[k].bytewise_construction && !destroys(k);
        else
            bytewise &= entity_table[k].bytewise_assignment;
    return bytewise;
}

/* [impl.clang] -fms-compatibility of the versions before MSVC 2015 (and no
   version given: not told apart here): the copy assignment operator is kept
   beside a declared move member, and a move assignment operator changes no
   implicit constructor; the Windows target is MSVC 2015 or later */
bool SemanticAnalysis::old_microsoft_moves() const
{
    return tokens.files.behavior.microsoft_compatibility &&
           !tokens.files.behavior.microsoft_abi;
}

/* [class.copy.ctor]/6, [class.copy.assign]/2: whether the implicit copy
   member of class c of that kind is deleted, as c declares a move member.
   ([ext.clang] before C++11 the move members, && an extension, delete none) */
bool SemanticAnalysis::copy_deleted_by_move(EntityIndex c,
                                            ImplicitMember kind) const
{
    bool constructor =
        user_declared_member(c, ImplicitMember::MoveConstructor) != 0;
    bool assignment =
        user_declared_member(c, ImplicitMember::MoveAssignment) != 0;
    if (old_microsoft_moves()) {
        constructor &= kind == ImplicitMember::CopyConstructor;
        assignment = false;
    }
    return tokens.files.behavior.has(LanguageFeature::RvalueReferences) &&
           (constructor || assignment);
}

/* [class.copy.ctor]/8, [class.copy.assign]/4: whether class c has an implicit
   move member of that kind: it declares no copy or move member or destructor */
bool SemanticAnalysis::declares_implicit_move(EntityIndex c,
                                              ImplicitMember kind) const
{
    bool none = tokens.files.behavior.has(LanguageFeature::RvalueReferences) &&
                !user_declared_destructor(c);
    for (ImplicitMember other :
         {ImplicitMember::CopyConstructor, ImplicitMember::MoveConstructor,
          ImplicitMember::CopyAssignment, ImplicitMember::MoveAssignment})
        none &= (kind == ImplicitMember::MoveConstructor &&
                 other == ImplicitMember::MoveAssignment &&
                 old_microsoft_moves()) ||
                !user_declared_member(c, other);
    return none;
}

/*
 * [class.copy.assign]: the assignment operators class c, just complete, has
 * beside those it declares itself: /2 a copy one, deleted where c declares a
 * move member; /4 a move one, where c declares no copy member, move member or
 * destructor.  Each implicit or defaulted one is judged here (deleted,
 * trivial, non-throwing).  None is an entity where c assigns its bytes
 * (implicit_is_bytewise), but for a use that names it (named).
 */
void SemanticAnalysis::implicit_assignments(EntityIndex c, bool named)
{
    OwnedArray<EntityIndex> declared;
    special_members(c, ImplicitMember::CopyAssignment, declared);
    special_members(c, ImplicitMember::MoveAssignment, declared);
    /* ([temp.constr.decl]/3 leaves a member's constraint for its use; which
       special members are eligible is known from the class's end) */
    for (EntityIndex f : declared)
        constraint_unsatisfied_now(f);
    keep_most_constrained(declared);
    const bool deletes_copy =
        entity_table[c].closure_assignment_deleted ||
        copy_deleted_by_move(c, ImplicitMember::CopyAssignment);
    const bool moves =
        declares_implicit_move(c, ImplicitMember::MoveAssignment);
    if (!named && !deletes_copy &&
        !entity_table.find(c, operator_name(PreprocessingOpOrPunc::Equal)) &&
        implicit_is_bytewise(c, false)) {
        entity_table[c].bytewise_assignment = true;
        return;
    }
    if (!user_declared_member(c, ImplicitMember::CopyAssignment)) {
        /* /2: "X& X::operator=(const X&) if each direct base class B ...
           has a copy assignment operator whose parameter is of type const
           B&, const volatile B&, or B, and" each member of class type */
        Qualifiers source_cv = cv_const;
        if (!subobjects_copy_from_const(c, ImplicitMember::CopyAssignment))
            source_cv = cv_none;
        EntityIndex f =
            declare_assignment(c, ImplicitMember::CopyAssignment, source_cv);
        entity_table[f].deleted = deletes_copy;
    }
    if (moves)
        declare_assignment(c, ImplicitMember::MoveAssignment, cv_none);
    uint32_t name = operator_name(PreprocessingOpOrPunc::Equal);
    for (EntityIndex f = entity_table.find(c, name);
         f && entity_table[f].enclosing == c;
         f = entity_table[f].details().next_overload) {
        if (!entity_table[f].implicit && !declared_deleted(f))
            continue;
        ImplicitMember kind = ImplicitMember::CopyAssignment;
        if (move_assignment_operator(f, c))
            kind = ImplicitMember::MoveAssignment;
        judge_member(c, f, kind);
        yield_if_ignored(f, declared);
        Entity &made = entity_table[f];
        if (made.deleted &&
            !tokens.files.behavior.has(LanguageFeature::RvalueReferences)) {
            /* C++03 has no deleted functions: an error at the class where
               the operator is used (cxx03_assignment_used) */
            made.trivial = true;
            made.deleted = false;
            cxx03_ill_formed_assignments.append(
                {.entity = c, .specifier = current_declaration});
        }
    }
}

/*
 * [class.copy.assign]/2: class c has assignment operators for lookup to find
 * where operator= is named (x.operator=(y), B::operator=(y)), and a
 * definition of the trivial ones for one whose address is taken: entities
 * and definitions made only from here on.  at: where it is named.
 */
AnalysisResult SemanticAnalysis::named_assignment_operators(EntityIndex c,
                                                            SyntaxRef at)
{
    require_complete(c);
    const Entity &x = entity_table[c];
    if (x.kind != Entity::Kind::ClassType || !x.details().size)
        return AnalysisResult::WellFormed;
    if (x.bytewise_assignment &&
        !entity_table.find(c, operator_name(PreprocessingOpOrPunc::Equal)))
        implicit_assignments(c, true);
    /* the enclosing function's state kept aside, as for a lambda's body */
    FunctionContext enclosing_function = std::move(function_state);
    function_state = FunctionContext();
    OwnedArray<EntityIndex> enclosing_block_variables =
        static_cast<OwnedArray<EntityIndex> &&>(block_variables);
    block_variables = OwnedArray<EntityIndex>();
    ScopedValue in_scope(current_scope);
    ScopedValue in_declaration(current_declaration);
    AnalysisResult r = implicit_assignment_definitions(c, at, true);
    function_state = std::move(enclosing_function);
    block_variables =
        static_cast<OwnedArray<EntityIndex> &&>(enclosing_block_variables);
    return r;
}

/*
 * The bodies of class c's implicitly-declared assignment operators
 * ([class.copy.assign]/12, /13): each base and member of *this assigned
 * from the corresponding one of the source, then return *this.  A trivial
 * one copies the bytes where it is called, and has a body only once named.
 */
AnalysisResult SemanticAnalysis::implicit_assignment_definitions(EntityIndex c,
                                                                 SyntaxRef n,
                                                                 bool named)
{
    uint32_t name = operator_name(PreprocessingOpOrPunc::Equal);
    OwnedArray<EntityIndex> operators;
    for (EntityIndex f = entity_table.find(c, name);
         f && entity_table[f].enclosing == c;
         f = entity_table[f].details().next_overload)
        if (entity_table[f].implicit && !entity_table[f].deleted &&
            !entity_table[f].definition && (named || !entity_table[f].trivial))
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
    /* [class.copy.assign]/7: one that would be deleted is ill-formed when
       defaulted after its first declaration ([dcl.fct.def.default]/5) */
    ImplicitMember kind = ImplicitMember::CopyAssignment;
    if (move_assignment_operator(f, c))
        kind = ImplicitMember::MoveAssignment;
    QualifiedType parameter =
        type_table.parameters(entity_table[f].type.unqualified())[0];
    if (judge_special_member(c, kind,
                             type_table[parameter.unqualified()].operand.cv())
            .deleted)
        return ill_formed(n,
                          "a defaulted assignment operator of a class with a "
                          "subobject that cannot be assigned is deleted",
                          "class.copy.assign");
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
       choose_special_member has it) */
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
            if (entity_table[k].bytewise_assignment && empty_class(k))
                /* no bytes */
                continue;
            ExpressionMeaning result;
            {
                ScopedValue<bool> of_base(special_member_of_base,
                                          entity_table[e].base_subobject);
                VTRY_SET(r, assignment_of(n, at, PreprocessingOpOrPunc::Equal,
                                          SyntaxElement(), SyntaxElement(),
                                          object, from, result));
            }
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
            !entity_table[k].bytewise_assignment) {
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
        if (k && !entity_table[k].bytewise_assignment)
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
