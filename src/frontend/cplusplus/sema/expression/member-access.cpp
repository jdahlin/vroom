/*
 * member-access.cpp: [expr.ref] Class member access, and the two other ways an
 * expression names a member: [expr.prim.this] and an unqualified name of
 * a non-static member in a member function ([class.mfct.non-static]/2).
 *
 *     postfix-expression:
 *         postfix-expression . template_opt id-expression
 *         postfix-expression -> template_opt id-expression
 *
 * The grammar is postfix-expression.cpp's.  An id-expression that is an
 * identifier, naming a non-static data member or member function (or an
 * overload set of them, [over.call.func]/2) of the class or of one of its bases
 * (there are no static data members yet).
 */
#include "../../cplusplus-internal.h"
#include "frontend/cplusplus/sema.h"

namespace cplusplus
{

/*
 * [expr.prim.this]/1: "The keyword this names a pointer to the object for
 * which a non-static member function ([class.this]) is invoked ... The
 * expression this is a prvalue."  /2: "If a declaration declares a member
 * function or member function template of a class X, the expression this
 * is a prvalue of type "pointer to cv-qualifier-seq X" between the
 * optional cv-qualifier-seq and the end of the function-definition"; /3:
 * "It shall not appear within the declaration of a static member function
 * ... it shall not appear elsewhere."
 */
AnalysisResult SemanticAnalysis::this_pointer(TokenIndex t,
                                              ExpressionMeaning &m)
{
    if (current_lambda())
        return captured_this(t, m);
    return function_this(t, m);
}

/* [expr.prim.this]/3: the class defined now (no closure type) is local to
   a member function of this's class, whose this its member declarations
   are not inside: its enclosing scopes reach a function before that
   class */
bool SemanticAnalysis::this_outside_local_class() const
{
    const Optional<sema::Declared> e = function_state.this_entity;
    if (!e || !defining_class ||
        entity_table[scope_of(defining_class)].details().lambda)
        return false;
    const struct Type &pointee =
        type_table[signature(index_of(e)).result().unqualified()];
    if (pointee.kind != Type::Kind::ClassType ||
        pointee.entity == scope_of(defining_class))
        return false;
    for (sema::Scope s = entity_table[scope_of(defining_class)].enclosing;
         !s.is_global(); s = s.parent()) {
        if (entity_table[s].kind == Entity::Kind::Function)
            return entity_table[s].enclosing == pointee.entity;
        if (s == pointee.entity)
            return false;
    }
    return false;
}

/* this in the function analysed now, its own (a lambda's function call
   operator's: its closure object's address) */
AnalysisResult SemanticAnalysis::function_this(TokenIndex t,
                                               ExpressionMeaning &m)
{
    const Optional<sema::Declared> e = function_state.this_entity;
    /* a generic lambda's specialization: its lambda-declarator analysed
       again, away from the member function the lambda-expression is in,
       whose this it names ([expr.prim.this]/2); in an unevaluated operand
       (decltype(f(this))) only its type matters */
    QualifiedType unbound = specializing_lambda_this;
    if (in_declarator_with_this())
        unbound = declarator_this;
    if (!e && unevaluated && unbound.unqualified()) {
        m = ExpressionMeaning();
        m.category = ValueCategory::Prvalue;
        m.type = unbound;
        m.evaluation = Constness::NotConstant;
        /* never evaluated: a leaf that only has the type */
        m.node = expression_node(SemanticNode::Kind::Constant, m, t, 0);
        return AnalysisResult::WellFormed;
    }
    if (!e) {
        if (current_class())
            return ill_formed_at_token(t,
                                       "the expression this shall not "
                                       "appear within the declaration of a "
                                       "static member function",
                                       "expr.prim.this");
        return ill_formed_at_token(t,
                                   "the expression this shall appear only in "
                                   "a member function or a default member "
                                   "initializer",
                                   "expr.prim.this");
    }
    /* [expr.prim.this]/3: "It shall not appear ... elsewhere": a member
       declaration of a local class in a member function is not inside that
       function's this (its own member functions have theirs) */
    if (this_outside_local_class())
        return ill_formed_at_token(t,
                                   "the expression this shall appear only in "
                                   "a member function or a default member "
                                   "initializer of its class",
                                   "expr.prim.this");
    const sema::Declared self = e.value();
    if (entity_table[self].argument_bound)
        argument_named = true;
    m = ExpressionMeaning();
    m.category = ValueCategory::Lvalue;
    m.type = entity_table[self].type;
    m.entity = self;
    m.evaluation = Constness::NotConstant;
    m.node = expression_node(SemanticNode::Kind::Entity, m, t, self.index());
    AnalysisResult r = operand_value(current_declaration, m);
    m.evaluation = Constness::NotConstant;
    keep_restrict_this(entity_table[self].type, m);
    return r;
}

/* [ext:gnu_restrict] this of a __restrict member function is X *__restrict
   as a prvalue too, as clang has it */
void SemanticAnalysis::keep_restrict_this(QualifiedType variable,
                                          ExpressionMeaning &m)
{
    if (variable.cv().has(cv_restrict))
        m.type = QualifiedType::make(m.type.unqualified(), cv_restrict);
}

/* [expr.unary.op]/1: "The unary * operator performs indirection: the
   expression to which it is applied shall be a pointer to an object type
   ... and the result is an lvalue referring to the object" */
AnalysisResult SemanticAnalysis::this_object(TokenIndex t, ExpressionMeaning &m,
                                             bool own)
{
    AnalysisResult r = AnalysisResult::WellFormed;
    if (own)
        r = function_this(t, m);
    else
        r = this_pointer(t, m);
    if (r != AnalysisResult::WellFormed)
        return r;
    m.type = type_table[m.type.unqualified()].operand;
    m.category = ValueCategory::Lvalue;
    m.evaluation = Constness::NotConstant;
    m.entity = {};
    m.node = expression_node(SemanticNode::Kind::Indirection, m, t, m.node);
    return AnalysisResult::WellFormed;
}

/* [dcl.init]/8: whether the value-initialization of the class is its
   zero-initialization alone: no constructor to call, of it, a base class or
   a member */
bool SemanticAnalysis::trivial_zero_initialized(sema::Class c)
{
    if (!trivial_default_constructor(c))
        return false;
    for (sema::Field member_index : c.members()) {
        const Entity &m = entity_table[member_index];
        if (m.kind != Entity::Kind::Variable || !m.nonstatic_member)
            continue;
        const struct Type &t = type_table[m.type.unqualified()];
        if (t.kind == Type::Kind::ClassType &&
            !trivial_zero_initialized(class_of(m.type)))
            return false;
    }
    return true;
}

/* [over.call.func]: the token t names the function called, and e begins
   an overload set */
bool SemanticAnalysis::overload_set_called(TokenIndex t, sema::Declared e) const
{
    return t == overloaded_callee &&
           entity_table[e].kind == Entity::Kind::Function &&
           entity_table[e].details().next_overload;
}

/*
 * [expr.ref]/6.2 and /6.3: the member e of the object m, a glvalue (or a
 * prvalue, materialized: [basic.lval]/7) of the member's class.
 */
AnalysisResult SemanticAnalysis::member_access(
    TokenIndex at, sema::Declared e, ExpressionMeaning &m,
    Optional<sema::Class> written_class, Optional<sema::Scope> bound_in,
    Optional<sema::Scope> reachable_in)
{
    /* E1.E2 names no structured binding, whatever E1 does */
    m.binding = {};
    Optional<sema::Class> object_class = class_or_none(m.type);
    const Optional<sema::Declared> through = declared_or_none(
        entity_table[entity_table[e].enclosing].details().anonymous_object);
    if (entity_table[e].nonstatic_member && through &&
        entity_table[*through].nonstatic_member) {
        /* [class.union.anon]/1: a member of an anonymous union, of its
           unnamed object (one of a namespace or block, an anonymous union
           variable, is the object m already) */
        VTRY(r, member_access(at, *through, m, written_class));
        object_class = class_or_none(m.type);
    }
    /* [class.temporary]/2: a member of a value-initialized temporary whose
       class is not trivially zero-initialized (the evaluator has no rule for
       zero-initialization before a non-constexpr constructor) in a
       namespace-scope initializer: not analysed; one in a constant
       expression's evaluation only (constant_only) is, and one in an
       unevaluated operand, which makes no temporary ([expr.context]/1) */
    if (aggregate_prvalue(m) && !at_block_scope() && !unevaluated &&
        semantics[m.node].kind == SemanticNode::Kind::Zero &&
        !trivial_zero_initialized(*object_class)) {
        if (constant_only) {
            constant_only_temporaries++;
        } else {
            return not_supported_because(
                current_declaration, "class.temporary",
                "a member of an aggregate prvalue at namespace scope");
        }
    }
    VTRY(destroyed, temporary_destroyed(at, m));
    /* [class.access]/4: of an overloaded function called, "access control
       is applied to the function selected by overload resolution"
       (call_function), not to the name's first declaration */
    /* [class.protected]/1: the object expression's class, not that of
       the base subobject a qualified name converted it to */
    Optional<sema::Class> accessed_through = object_class;
    if (written_class)
        accessed_through = written_class;
    if (!overload_set_called(at, e)) {
        VTRY(allowed,
             member_access_allowed(at, e, accessed_through, object_class));
    }
    /* a copy: a node's types are completed ([temp.inst]/2), and what that
       instantiates moves the entities */
    const Entity x = entity_table[e];
    /* [class.conv.fct]/1: a conversion function is named by its target type
       (conversion_function_for found the one of the type): the function
       itself, not the set of the class's conversion functions */
    Optional<sema::Declared> next_overload =
        declared_or_none(x.details().next_overload);
    if (x.conversion_function)
        next_overload = {};
    /* [namespace.udecl]/1: a set whose functions using-declarations
       brought from different bases is called on the object as it is: the
       call converts it to the class of the function chosen (call_with) */
    bool from_several_classes = false;
    if (x.kind == Entity::Kind::Function && next_overload &&
        at == overloaded_callee) {
        OwnedArray<sema::Function> set;
        overload_set(function_or_none(e), set);
        for (sema::Function f : set)
            if (entity_table[f].enclosing != entity_table[set[0]].enclosing)
                from_several_classes = true;
    }
    if (x.nonstatic_member && x.enclosing != scope_of(object_class) &&
        !from_several_classes) {
        /* [class.derived]/1: a member of a base class, of the base class
           subobject (accessible() above already checked access to the member
           through object_class, including public using-declarations of private
           base members, [class.access.base]/5) */
        VTRY(r, to_base(at, x.enclosing.to_class(), m, false, true));
    }
    if (x.kind == Entity::Kind::Variable && x.nonstatic_member) {
        /* [expr.ref]/6.2: "If E2 is a non-static data member and the type
           of E1 is "cq1 vq1 X", and the type of E2 is "cq2 vq2 T", the
           expression designates the corresponding member subobject of the
           object designated by the first expression.  If E1 is an lvalue,
           then E1.E2 is an lvalue; otherwise E1.E2 is an xvalue. ... The
           type of E1.E2 is "cq12 vq12 T"." */
        SemanticIndex object = m.node;
        /* "If E2 is declared to be a mutable member, then the type of E1.E2
           is vq12 T" */
        Qualifiers object_cv = m.type.cv();
        if (x.mutable_member)
            object_cv -= cv_const;
        Qualifiers cv = object_cv | x.type.cv();
        ExpressionMeaning result;
        result.type = QualifiedType::make(x.type.unqualified(), cv);
        /* an array's cv-qualifiers are its elements' ([basic.type.qualifier]/3) */
        if (type_table[x.type.unqualified()].kind == Type::Kind::Array)
            result.type = add_cv(x.type, object_cv);
        result.category = ValueCategory::Xvalue;
        if (m.category == ValueCategory::Lvalue)
            result.category = ValueCategory::Lvalue;
        const struct Type &declared = type_table[x.type.unqualified()];
        if (declared.kind == Type::Kind::LvalueReference ||
            declared.kind == Type::Kind::RvalueReference) {
            /* [expr.ref]/6.1: "If E2 is declared to have type "reference
               to T", then E1.E2 is an lvalue of type T." */
            result.type = declared.operand;
            result.category = ValueCategory::Lvalue;
        }
        result.evaluation = Constness::Unknown;
        if (m.evaluation == Constness::NotConstant && !aggregate_prvalue(m))
            result.evaluation = Constness::NotConstant;
        result.node = expression_node(SemanticNode::Kind::Member, result, at,
                                      object, e.index());
        /* [expr.ref]/6.2: "If E2 is a bit-field, E1.E2 is a bit-field." */
        if (x.bit_field)
            result.bit_field_width = x.details().bit_width;
        m = result;
        return AnalysisResult::WellFormed;
    }
    /* [over.match.funcs]/2, /4: a set that begins with a static member
       function and has a non-static one is resolved with the object as the
       implied object argument (a static one is considered to match any
       object) */
    bool mixed_set = false;
    if (x.kind == Entity::Kind::Function && !x.nonstatic_member &&
        at == overloaded_callee)
        for (sema::Declared overload : overloads_of(next_overload))
            if (entity_table[overload].nonstatic_member ||
                entity_table[overload].explicit_object)
                mixed_set = true;
    /* [over.match.funcs]/4 (C++23): the object expression of an explicit
       object member function is its first argument: bound as one's
       object is, the call turns it into the argument (call_candidates) */
    bool explicit_object =
        x.kind == Entity::Kind::Function && x.explicit_object;
    /* [over.call.func]: a set of static member functions alone, called
       through an object, is resolved like a mixed one */
    bool static_set = x.kind == Entity::Kind::Function && next_overload &&
                      at == overloaded_callee;
    if (x.kind == Entity::Kind::Function &&
        (x.nonstatic_member || mixed_set || explicit_object || static_set)) {
        /* [expr.ref]/6.3.2: "Otherwise, if E1.E2 refers to a non-static
           member function and the type of E2 is "function of
           parameter-type-list cv ref-qualifier_opt returning T", then
           E1.E2 is a prvalue.  The expression designates a non-static
           member function.  The expression can be used only as the
           left-hand operand of a member function call." */
        /* [basic.lval]/7: "Whenever a prvalue appears as an operand of an
           operator that expects a glvalue for that operand, the temporary
           materialization conversion is applied to convert the expression
           to an xvalue."  One with a destructor is destroyed at the end of
           the full-expression ([class.temporary]/4): lowering holds it in
           a temporary of the full-expression. */
        /* [class.this]/3: "A member function whose type has a
           cv-qualifier-seq cv1 can be called on an object expression of
           type cv2 T only if cv1 is the same as or more cv-qualified than
           cv2." */
        /* [over.over]/1 (named_entity); with more than one function the
           cv-qualifiers are the implicit object parameter's, of
           overload resolution ([over.match.funcs]/4) */
        /* [expr.ref]/6.3.2 for each function of the set: a set of
           non-static member functions only (no templates), named but not
           called, can never be used ([over.over] forms no pointer from
           E1.E2) */
        if (next_overload && at != overloaded_callee && x.nonstatic_member &&
            !x.details().member_templates) {
            bool all_nonstatic = true;
            for (sema::Declared overload : overloads_of(next_overload))
                if (entity_table[overload].kind != Entity::Kind::Function ||
                    !entity_table[overload].nonstatic_member ||
                    entity_table[overload].explicit_object)
                    all_nonstatic = false;
            if (all_nonstatic)
                return ill_formed_at_token(
                    at,
                    "an expression designating a non-static member function "
                    "can be used only as the left-hand operand of a member "
                    "function call",
                    "expr.ref");
        }
        if (next_overload && at != overloaded_callee)
            return not_supported_because(
                current_declaration, "over.over",
                "an overloaded member function named without a call");
        if (!next_overload) {
            /* [dcl.fct.def.delete]/2 */
            VTRY(r, deleted_use(at, function_of(e)));
        }
        if (m.type.cv().without(x.member_cv | cv_unaligned) && !next_overload &&
            !explicit_object)
            return ill_formed_at_token(at,
                                       "a member function can be called on "
                                       "an object expression only if its "
                                       "cv-qualifier-seq is the same as or "
                                       "more cv-qualified than the object's",
                                       "class.this");
        ExpressionMeaning address;
        address.type =
            QualifiedType::make(type_table.pointer_to(m.type), cv_none);
        address.category = ValueCategory::Prvalue;
        address.evaluation = Constness::NotConstant;
        address.node =
            expression_node(SemanticNode::Kind::Address, address, at, m.node);
        /* (an overload set's: the call deduces the function it chooses) */
        if (!next_overload) {
            for (sema::Declared fn : overloads_of(e))
                if (contains_placeholder(signature(fn.index()).result()))
                    deduce_member_body_now(function_of(fn.index()));
        }
        ExpressionMeaning result;
        result.type = entity_table[e].type;
        result.category = ValueCategory::Prvalue;
        result.evaluation = Constness::NotConstant;
        /* the class of the object expression as written, before the
           conversion to the member's class above: [class.protected]/1's
           check of the function chosen is made against it */
        const NodeOperands naming = {.c = index_of(accessed_through).index()};
        result.node =
            expression_node(SemanticNode::Kind::BoundMemberFunction, result, at,
                            address.node, e.index(), 0, &naming);
        m = result;
        return AnalysisResult::WellFormed;
    }
    if ((x.kind == Entity::Kind::Variable || x.kind == Entity::Kind::Function ||
         x.kind == Entity::Kind::Enumerator) &&
        !x.nonstatic_member && !x.details().next_overload) {
        /* [expr.ref]/6.1: "If E2 is a static data member and the type of E2
           is T, then E1.E2 is an lvalue; the expression designates the named
           member of the class."  /6.3.1: "If it refers to a static member
           function and the type of E2 is "function of parameter-type-list
           returning T", then E1.E2 is an lvalue; the expression designates
           the static member function."  /1: "The postfix expression before
           the dot or arrow is evaluated", first, as a comma's left operand */
        SemanticIndex object = m.node;
        Constness object_evaluation = m.evaluation;
        ExpressionMeaning result;
        VTRY(r, named_entity(at, e, result, true,
                             {.bound_in = bound_in,
                              .naming = accessed_through,
                              .reachable_in = reachable_in}));
        /* [impl.clang] with -fms-compatibility, clang takes a member
           enumerator named through an object that is no constant as a
           constant (s->E in an array bound); an object that is no variable is
           evaluated, so the result is no constant */
        bool enumerator_through_object =
            x.kind == Entity::Kind::Enumerator &&
            tokens.files.behavior.microsoft_compatibility && m.entity &&
            entity_table[m.entity].kind == Entity::Kind::Variable;
        if (object_evaluation != Constness::Constant &&
            result.evaluation != Constness::NotConstant &&
            !enumerator_through_object)
            result.evaluation = Constness::Unknown;
        result.entity = {};
        result.node = expression_node(SemanticNode::Kind::Comma, result, at,
                                      object, result.node);
        m = result;
        return AnalysisResult::WellFormed;
    }
    /* [expr.ref]: a member type is not named with . or -> */
    if (entity_table[e].kind == Entity::Kind::ClassType ||
        entity_table[e].kind == Entity::Kind::Enumeration ||
        entity_table[e].kind == Entity::Kind::TypedefName)
        return ill_formed_at_token(
            at, "a type member cannot be named with . or ->", "expr.ref");
    /* [over.over]/1: no target selects from an overload set named through
       an object expression: only a call does */
    if (entity_table[e].kind == Entity::Kind::Function &&
        at != overloaded_callee)
        return ill_formed_at_token(
            at, "an overloaded member function named without a call",
            "over.over");
    /* an enumerator, an overloaded static member function */
    return not_supported_because(
        current_declaration, "expr.ref",
        "a member access naming a member of an unhandled kind");
}

/*
 * [class.mfct.non-static]/2: "When an id-expression that is not part of a
 * class member access syntax and not used to form a pointer to member is
 * used in a member of class X in a context where this can be used, if name
 * lookup resolves the name in the id-expression to a non-static non-type
 * member of some class C, and if either the id-expression is potentially
 * evaluated or C is X or a base class of X, the id-expression is
 * transformed into a class member access expression using (*this) as the
 * postfix-expression to the left of the . operator."
 */
AnalysisResult
SemanticAnalysis::implicit_member_access(TokenIndex at, sema::FieldOrFunction e,
                                         ExpressionMeaning &m,
                                         Optional<sema::Class> naming)
{
    bool ambiguous = false;
    /* [class.union.anon]/1: a member of an anonymous union is one of the
       class whose member its unnamed object is */
    sema::Class member_of = entity_table[e].enclosing.to_class();
    while (entity_table[member_of].details().anonymous_object) {
        const sema::Declared object =
            declared_of(entity_table[member_of].details().anonymous_object);
        if (!entity_table[object].nonstatic_member) {
            /* [class.union.anon]/1, /3: "an anonymous union variable" (of
               a namespace, static, or of a block, automatic): the name
               designates a member of that variable, no this needed */
            ExpressionMeaning variable;
            VTRY(r, named_entity(at, object, variable, false));
            VTRY_SET(r, member_access(at, declared_of(e), variable));
            m = variable;
            return AnalysisResult::WellFormed;
        }
        member_of = entity_table[object].enclosing.to_class();
    }
    Optional<sema::Class> cls = current_class();
    if (!cls)
        cls = defining_class;
    bool of_current = cls && (member_of == cls->index() ||
                              base_step(cls, member_of, ambiguous));
    ExpressionMeaning object;
    /* (a local class's member declaration has no this: [expr.prim.this]/3) */
    if ((!has_this_object() || !of_current || this_outside_local_class()) &&
        unevaluated && entity_table[e].kind == Entity::Kind::Variable &&
        entity_table[e].nonstatic_member) {
        /* (C++11's N2253 allows a non-static data member in an unevaluated
           operand; before it clang's "invalid use of non-static data
           member") */
        if (tokens.files.behavior.edition < StandardEdition::Cplusplus11)
            return ill_formed_at_token(
                at,
                "a non-static data member can be used only as part of a "
                "class member access or to form a pointer to member",
                "expr.prim.id");
        /* [expr.prim.id]/3: "An id-expression that denotes a non-static
           data member ... can only be used: as part of a class member
           access in which the object expression refers to the member's
           class or a class derived from that class, or to form a pointer to
           member, or if that id-expression denotes a non-static data member
           and it appears in an unevaluated operand."  Any class's, S::m in
           sizeof included: the object is the member's class's, an lvalue,
           not evaluated */
        sema::Class object_class = member_of;
        /* [class.access.base]/5: named in the class naming, or found from
           the class it is used in: a base's protected member there */
        if (naming && derived_from(*naming, member_of))
            object_class = *naming;
        else if (!naming && of_current)
            object_class = *cls;
        object.type = entity_table[object_class].type;
        object.category = ValueCategory::Lvalue;
        object.evaluation = Constness::NotConstant;
        object.node =
            expression_node(SemanticNode::Kind::Indirection, object, at, 0);
        VTRY(r, member_access(at, declared_of(e), object));
        m = object;
        return AnalysisResult::WellFormed;
    }
    /* (a lambda-expression in a static member function: the closure's this
       is not the class's, [expr.prim.lambda.closure]/12) */
    bool without_this =
        !function_state.this_entity && !in_declarator_with_this();
    if (Optional<LambdaContext &> l = current_lambda())
        without_this = without_this || (!l->enclosing_this.unqualified() &&
                                        !in_declarator_with_this());
    if (without_this || !of_current) {
        /* [class.static.mfct]/1: an overload set containing both non-static
           and static member functions can still be called without `this`:
           the whole set is resolved, and a non-static one chosen is the
           call's error (resolve_call) */
        if (entity_table[e].kind == Entity::Kind::Function) {
            bool any_static = false;
            for (sema::Declared o : overloads_of(e))
                any_static = any_static || !entity_table[o].nonstatic_member;
            if (any_static) {
                m.type = entity_table[e].type;
                m.category = ValueCategory::Lvalue;
                m.evaluation = Constness::Constant;
                m.entity = declared_of(e);
                m.node = expression_node(SemanticNode::Kind::Entity, m, at,
                                         e.index());
                return AnalysisResult::WellFormed;
            }
        }
        /* [over.call.func]/3: without this "a contrived object" is the
           implied one, and a non-static member selected with it makes the
           call ill-formed */
        if (declarator_static_member && unevaluated && of_current &&
            entity_table[e].kind == Entity::Kind::Function)
            return ill_formed_at_token(at,
                                       "a non-static member function shall "
                                       "not be called without an object in "
                                       "the declaration of a static member "
                                       "function",
                                       "over.call.func");
        /* [expr.prim.id]/2 (C++20): "An id-expression that denotes a
           non-static data member or non-static member function of a class
           can only be used: as part of a class member access ..., or to
           form a pointer to member, or if that id-expression denotes a
           non-static data member and it appears in an unevaluated
           operand": a data member of an enclosing class named in a member
           function of the nested one, evaluated, is none of them */
        if (function_state.this_entity && !of_current && !unevaluated &&
            entity_table[e].kind == Entity::Kind::Variable &&
            entity_table[e].nonstatic_member && cls && !cls->is_lambda() &&
            lexically_enclosed_in(cls.value(), member_of))
            return ill_formed_at_token(
                at,
                "a non-static data member can be used only as part of a "
                "class member access, to form a pointer to member, or in an "
                "unevaluated operand",
                "expr.prim.id");
        /* (no this at all: a function that is no member's, evaluated:
           with anonymous-union members, with_anon's S::c) */
        if (!function_state.this_entity && !in_declarator_with_this() &&
            function_state.active && !unevaluated && !cls &&
            entity_table[e].kind == Entity::Kind::Variable &&
            entity_table[e].nonstatic_member)
            return ill_formed_at_token(
                at,
                "a non-static data member can be used only as part of a "
                "class member access, to form a pointer to member, or in an "
                "unevaluated operand",
                "expr.prim.id");
        /* (a static member function names a member its class inherits,
           evaluated: no object) */
        if (!function_state.this_entity && !in_declarator_with_this() &&
            function_state.active && !unevaluated && cls && !cls->is_lambda() &&
            entity_table[e].kind == Entity::Kind::Variable &&
            entity_table[e].nonstatic_member &&
            ((cls->index() == member_of && !instantiation_depth) ||
             derived_from(cls.value(), member_of)))
            return ill_formed_at_token(
                at, "invalid use of a member in a static member function",
                "expr.prim.id");
        /* [class.mfct.non-static]/3 (its implied this is a nested
           class's): a non-static member function of an enclosing class
           called in a member function of the nested one, its only
           function of that name */
        if (function_state.this_entity && !of_current && !unevaluated &&
            entity_table[e].kind == Entity::Kind::Function &&
            entity_table[e].nonstatic_member &&
            !entity_table[e].details().next_overload && cls &&
            !cls->is_lambda() &&
            lexically_enclosed_in(cls.value(), member_of) &&
            !derived_from(cls.value(), member_of))
            return ill_formed_at_token(
                at,
                "a non-static member function of an enclosing class called "
                "without an object of it",
                "class.mfct.non-static");
        /* [expr.prim.id]/2 allows an unevaluated operand since C++11 (and a
           default member initializer has a this); before it a non-static
           data member's name is only for a member function's body, a
           mem-initializer, a class member access or a pointer to member:
           outside every function, even unevaluated (sizeof(x) in a nested
           class's member declaration), it is ill-formed */
        if (!function_state.this_entity && !in_declarator_with_this() &&
            !function_state.active &&
            tokens.files.behavior.edition < StandardEdition::Cplusplus11 &&
            entity_table[e].kind == Entity::Kind::Variable &&
            entity_table[e].nonstatic_member)
            return ill_formed_at_token(
                at, "invalid use of a non-static data member", "expr.prim.id");
        /* [expr.prim.id]/2: only a non-static data member may be named in
           an unevaluated operand without an object; a non-static member
           function's name outside every function, with no this (sizeof(f)
           in a nested class's member declaration), is ill-formed (not
           followed in an instantiation, whose substitution decides) */
        if (!function_state.this_entity && !in_declarator_with_this() &&
            !function_state.active && !instantiation_depth && !substituting &&
            entity_table[e].kind == Entity::Kind::Function &&
            entity_table[e].nonstatic_member &&
            !entity_table[e].details().next_overload)
            return ill_formed_at_token(
                at,
                "a non-static member function can be named only as part of "
                "a class member access or to form a pointer to member",
                "expr.prim.id");
        /* [expr.prim.id]/3: a non-static data member named where there is no
           this and no object, in an evaluated operand (a static data
           member's initializer, a static member function): clang's
           "invalid use of non-static data member" */
        if (!function_state.this_entity && !in_declarator_with_this() &&
            !unevaluated && !instantiation_depth && !substituting &&
            entity_table[e].kind == Entity::Kind::Variable &&
            entity_table[e].nonstatic_member)
            return ill_formed_at_token(
                at, "invalid use of a non-static data member", "expr.prim.id");
        /* [over.call.func]/3: a qualified call of a function set that
           holds no static member function has the contrived object as
           its implied one, and overload resolution decides (a set whose
           only candidates are deleted non-static ones, as libstdc++'s
           _Build_FUN, is a substitution failure in an unevaluated
           operand; a call of another without an object is clang's "call
           to non-static member function without an object argument") */
        bool all_deleted = entity_table[e].kind == Entity::Kind::Function;
        for (sema::Declared o : overloads_of(e))
            if (!as_function(o) || !function_of(o).deleted_as_declared())
                all_deleted = false;
        if (unevaluated && all_deleted) {
            m.type = entity_table[e].type;
            m.category = ValueCategory::Lvalue;
            m.evaluation = Constness::Constant;
            m.entity = e;
            m.node =
                expression_node(SemanticNode::Kind::Entity, m, at, e.index());
            return AnalysisResult::WellFormed;
        }
        /* in a static member function, or a member function unevaluated */
        return not_supported_because(
            current_declaration, "expr.prim.id",
            "a non-static member used without a usable this pointer");
    }
    VTRY(r, this_object(at, object));
    /* [expr.ref]/7 with [class.access.base]/6: a qualified-id's naming
       class is the step between (*this) and the member's class: B1::f in a
       class derived from B1 and B2, both derived from A, is B1's A::f,
       though A is an ambiguous base of the class (LLVM's
       MirroringOutputBackend calling ProxyOutputBackend1::createFileImpl) */
    Optional<sema::Class> written_class;
    if (naming &&
        type_table[object.type.unqualified()].entity != index_of(naming)) {
        bool through_ambiguous = false;
        bool member_ambiguous = false;
        if (base_step(
                class_or_none(type_table[object.type.unqualified()].entity),
                naming->to_class(), through_ambiguous) &&
            !through_ambiguous &&
            (index_of(naming) == member_of ||
             base_step(naming, member_of, member_ambiguous)) &&
            !member_ambiguous) {
            /* ([class.protected]/1: access is checked against the class
               of *this) */
            written_class =
                class_or_none(type_table[object.type.unqualified()].entity);
            /* [class.access.base]/6: "the reference is ill-formed if the left
               operand ... cannot be implicitly converted to the naming class
               of the right operand": to a base inaccessible here.  (A set
               with a static function may choose that one.) */
            bool any_static = !entity_table[e].nonstatic_member;
            if (entity_table[e].kind == Entity::Kind::Function)
                for (sema::Declared o : overloads_of(e))
                    any_static =
                        any_static || !entity_table[o].nonstatic_member;
            if (!any_static &&
                !accessible_named_in(written_class.value(), naming->to_class(),
                                     Access::Public, 0))
                return ill_formed_at_token(
                    at,
                    "the object cannot be converted to the class the member "
                    "is named in, an inaccessible base class",
                    "class.access.base");
            ScopedValue<bool> to_naming(implicit_member_object, true);
            VTRY_SET(r, to_base(at, naming->to_class(), object, false, true));
        }
    }
    /* [class.member.lookup]/6: a non-static data member found in several
       base class subobjects of its class is an ambiguous lookup, "the
       program is ill-formed" (a member function is chosen by overload
       resolution first, and may be static) */
    if (!naming && entity_table[e].kind == Entity::Kind::Variable &&
        entity_table[e].nonstatic_member &&
        type_table[object.type.unqualified()].entity != member_of) {
        bool several = false;
        (void)base_step(
            class_or_none(type_table[object.type.unqualified()].entity),
            member_of, several);
        if (several)
            return ill_formed_at_token(
                at,
                "a non-static member found in several base class subobjects "
                "of the same type is an ambiguous name lookup",
                "class.member.lookup");
    }
    ScopedValue<bool> through_this(implicit_member_object, true);
    VTRY_SET(r, member_access(at, declared_of(e), object, written_class));
    m = object;
    return AnalysisResult::WellFormed;
}

/* the simple-template-id of E1.f<T> and E1.template f<T>, else nothing */
SyntaxElement SemanticAnalysis::member_template_id(SyntaxRef n) const
{
    SyntaxElement id;
    if (n.size() == 3)
        id = first_element(n.elements(2));
    else if (n.size() == 4 &&
             first_element(n.elements(2)).is(StandardKeyword::Template))
        id = last_element(n.elements());
    if (id.is(SyntaxKind::QualifiedId) && id.size() >= 2)
        id = id.back();
    if (id.simple_template_id().template_name())
        return id;
    if (id.is(SyntaxKind::TemplateId) && id.size() >= 3 &&
        first_element(id.elements()).operator_function_id())
        return id;
    return SyntaxElement{};
}

/*
 * [expr.ref]/1-/2: the object expression of E1.E2 and E1->E2, analysed as
 * the glvalue of the object (E1->E2 is "(*(E1)).E2").  A pseudo-destructor's
 * is of scalar type ([expr.ref]/3: scalar_allowed), another's of class type
 * (/4).
 */
AnalysisResult SemanticAnalysis::member_object(SyntaxRef n, bool arrow,
                                               bool scalar_allowed,
                                               ExpressionMeaning &m)
{
    /* (the call's callee name, which analysing the object expression's
       calls changes) */
    TokenIndex callee = overloaded_callee;
    VTRY(r, expression(first_element(n.elements()), m));
    /* (a call in the object expression left it unset) */
    overloaded_callee = callee;
    /* [over.ref]/1: "An expression x->m is interpreted as
       (x.operator->())->m for a class object x of type T if T::operator->()
       exists and if the operator is selected as the best match function by
       the overload resolution mechanism", again while the result is one */
    std::array<TypeIndex, 16> chain;
    for (unsigned depth = 0; arrow; depth++) {
        if (type_table[m.type.unqualified()].kind != Type::Kind::ClassType)
            break;
        /* [over.ref]/1: a class met again is a cycle (clang's "circular
           pointer delegation detected") */
        for (unsigned seen = 0; seen < depth && seen < 16; seen++)
            if (chain[seen] == m.type.unqualified())
                return ill_formed(n,
                                  "a chain of operator-> that returns to a "
                                  "class it has met is circular",
                                  "over.ref");
        if (depth < 16)
            chain[depth] = m.type.unqualified();
        if (depth == 16)
            /* a chain of operator-> this long, or a cycle */
            return not_supported_because(n, "over.ref",
                                         "an operator-> chain deeper than 16");
        bool handled = false;
        VTRY_SET(r, unary_operator_function(
                        n, first_element(n.elements(1)).token(),
                        PreprocessingOpOrPunc::Arrow, false,
                        first_element(n.elements()), m, handled));
        if (!handled)
            break;
    }
    if (arrow) {
        VTRY_SET(r, operand_value(n, m));
        const struct Type pointer = type_table[m.type.unqualified()];
        if (pointer.kind != Type::Kind::Pointer ||
            (!scalar_allowed &&
             type_table[pointer.operand.unqualified()].kind !=
                 Type::Kind::ClassType)) {
            if (fundamental_of(m.type) == FundamentalType::None &&
                pointer.kind != Type::Kind::Pointer)
                return ill_formed(n,
                                  "-> on an operand that is no pointer or "
                                  "class with operator->",
                                  "expr.ref");
            /* [ext:clang_ext_vector_type]: v->xy, an element access of a
               vector, is not analysed */
            if (pointer.kind == Type::Kind::Pointer &&
                (type_table[pointer.operand.unqualified()].kind ==
                     Type::Kind::ExtVector ||
                 type_table[pointer.operand.unqualified()].kind ==
                     Type::Kind::Vector))
                return not_supported_because(
                    n, "ext.clang",
                    "member access through a pointer to a vector type");
            return ill_formed_at_token(first_element(n.elements(1)).token(),
                                       "the first expression of -> shall be a "
                                       "pointer to a class",
                                       "expr.ref");
        }
        m.type = pointer.operand;
        m.category = ValueCategory::Lvalue;
        if (m.evaluation != Constness::NotConstant)
            m.evaluation = Constness::Unknown;
        m.node = expression_node(SemanticNode::Kind::Indirection, m,
                                 n.first_token(), m.node);
    }
    return AnalysisResult::WellFormed;
}

/*
 * [expr.ref]/1-/4: E1.E2 and E1->E2.  /2: "For the first option (dot) the
 * first expression shall be a glvalue.  For the second option (arrow) the
 * first expression shall be a prvalue having pointer type.  The expression
 * E1->E2 is converted to the equivalent form (*(E1)).E2"; /4: "the object
 * expression shall be of class type.  The class type shall be complete
 * unless the class member access appears in the definition of that class.
 * ... The id-expression shall name a member of the class or of one of its
 * base classes."
 */
AnalysisResult SemanticAnalysis::member_reference(SyntaxRef n,
                                                  ExpressionMeaning &m)
{
    /* E1 . E2, E1 -> E2 */
    DeclarationTail access(n, 1);
    SyntaxElement op = access.first, member = access.second;
    bool arrow = op.is(PreprocessingOpOrPunc::Arrow);
    TokenIndex name = 0;
    Optional<sema::Scope> qual_class;
    SyntaxElement qualifier;
    bool conversion_id = false;
    QualifiedType conversion_target;
    if (member.is_identifier()) {
        name = member.token();
    } else if (member.is(SyntaxKind::QualifiedId) && member.size() >= 2 &&
               first_element(member.elements())
                   .is(SyntaxKind::NestedNameSpecifier)) {
        /* [expr.ref]/4: E1.B::m or E1->B::m (B looked up once the object's
           class is known, [basic.lookup.classref]) */
        qualifier = first_element(member.elements());
        SyntaxElement rhs = member.back();
        if (rhs.is_identifier()) {
            name = rhs.token();
        } else if (SyntaxElement t = rhs.simple_template_id().template_name()) {
            name = t.token();
        } else if (auto function = rhs.operator_function_id()) {
            DeclaratorMeaning function_name;
            VTRY(r, operator_function_id(function, function_name));
            name = function_name.id;
        } else if (rhs.is(SyntaxKind::ConversionFunctionId)) {
            /* [class.conv.fct]/1: E1.B::operator T */
            VTRY(r, conversion_type(rhs, conversion_target));
            conversion_id = true;
        } else {
            return not_supported_because(
                n, "expr.ref",
                "a template keyword member name of an unhandled form");
        }
    } else if (SyntaxElement id = member_template_id(n);
               id.is(SyntaxKind::SimpleTemplateId, SyntaxKind::TemplateId)) {
        /* [temp.names]/4: x.f<T>, x.template f<T>, x.operator()<T> */
        if (first_element(id.elements()).is_identifier()) {
            name = first_element(id.elements()).token();
        } else if (auto function =
                       first_element(id.elements()).operator_function_id()) {
            DeclaratorMeaning function_name;
            VTRY(r, operator_function_id(function, function_name));
            name = function_name.id;
        }
    } else if (auto function = member.operator_function_id()) {
        /* [over.oper]/1: x.operator->() names the member operator
           function: the keyword's token takes the operator's name */
        DeclaratorMeaning function_name;
        VTRY(r, operator_function_id(function, function_name));
        name = function_name.id;
    } else if (destructor_id(member)) {
        /* [expr.prim.id.dtor]/2: a destructor's name can be the callee of
           a call only (a parenthesized callee, (s.~S)(), is not analysed:
           the ) and ( after it tell it from (s.~S);) */
        TokenIndex after = n.end_token();
        bool parenthesized_callee =
            is_operator(tokens[after],
                        PreprocessingOpOrPunc::RightParenthesis) &&
            is_operator(tokens[after + 1],
                        PreprocessingOpOrPunc::LeftParenthesis);
        if (!parenthesized_callee)
            return ill_formed(n, "a reference to a destructor shall be called",
                              "expr.prim.id.dtor");
        return not_supported_because(
            n, "expr.prim.id.dtor",
            "a destructor name in a member access that is not called");
    } else if (member.is(SyntaxKind::ConversionFunctionId)) {
        /* [class.conv.fct]/1, [temp.mem]/5: explicit call to a conversion
           function or conversion function template (a.operator T()) */
        VTRY(r, conversion_type(member, conversion_target));
        conversion_id = true;
    } else {
        /* template, a qualified-id, a conversion function's or a literal
           operator's */
        return not_supported_because(n, "expr.ref",
                                     "a member name of an unhandled form");
    }
    /* (the call's callee name: member_object leaves it as it was) */
    TokenIndex callee = overloaded_callee;
    VTRY(r, member_object(n, arrow, false, m));
    const struct Type object = type_table[m.type.unqualified()];
    if (object.kind == Type::Kind::ExtVector && !arrow && name && !qualifier)
        return ext_vector_component(n, name, m);
    if (object.kind != Type::Kind::ClassType) {
        if (fundamental_of(m.type) == FundamentalType::None &&
            object.kind != Type::Kind::Pointer &&
            object.kind != Type::Kind::Array &&
            object.kind != Type::Kind::Function &&
            object.kind != Type::Kind::Enumeration &&
            object.kind != Type::Kind::PointerToMember)
            return not_supported_because(
                n, "expr.ref",
                "member access on an operand of an unhandled type");
        return ill_formed_at_token(op.token(),
                                   "the object expression of a class member "
                                   "access shall be of class type",
                                   "expr.ref");
    }
    const sema::Class c = class_of(object.entity);
    /* [temp.inst]/2: a specialization named only is defined here; one
       that cannot be is no class */
    require_complete(declared_or_none(c));
    if (qualifier) {
        /* [basic.lookup.classref]/4: the first name of the qualifier is
           looked up in the object's class as well as in the context of the
           whole expression (E1.A::m with A a member of E1's class) */
        NominatedScope qscope;
        VTRY(qr,
             nested_name_specifier(qualifier, false, false, optional_scope(c))
                 .into(qscope));
        if (!qscope.global && !qscope.dependent && !qscope.entity.is_global() &&
            entity_table[qscope.entity].kind == Entity::Kind::Enumeration) {
            /* [expr.ref]/6.2, [dcl.enum]/11: E1.Enum::e names the
               enumerator e, E1 evaluated first (TLI.ReciprocalEstimate::
               Disabled) */
            LookupResult found = lookup_qualified(
                qscope.entity, tokens.identifier(name), LookupFilter::Any);
            if (!found.entity || found.ambiguous || found.unknown ||
                entity_table[found.entity].kind != Entity::Kind::Enumerator)
                return not_supported_because(n, "expr.ref",
                                             "a name in an enumeration that "
                                             "is no enumerator");
            return member_access(member.first_token(), found.entity.value(), m);
        }
        /* [expr.ref]/4 (E2 names a member of E1's class or of one of
           its bases): E1.::m or E1.N::m, N a namespace, names none */
        if (!qscope.dependent &&
            entity_table[c].kind == Entity::Kind::ClassType &&
            (qscope.global ||
             (!qscope.entity.is_global() && entity_table[qscope.entity].kind ==
                                                Entity::Kind::NamespaceEntity)))
            return ill_formed(n,
                              "a qualified member name of a namespace names "
                              "no member of the object's class",
                              "expr.ref");
        require_complete(declared_or_none(qscope.entity));
        if (qscope.global || qscope.dependent || qscope.entity.is_global() ||
            entity_table[qscope.entity].kind != Entity::Kind::ClassType ||
            !entity_table[qscope.entity].details().size)
            return not_supported_because(n, "expr.ref",
                                         "a qualified pseudo-member name whose "
                                         "scope is not a complete class");
        qual_class = qscope.entity;
    }
    uint32_t made_by = entity_table[c].instantiation.number();
    if (entity_table[c].kind != Entity::Kind::ClassType) {
        /* ([temp.inst]/1: a specialization whose implicit instantiation
           this declaration found ill-formed, reported there) */
        if (made_by &&
            instantiations[InstantiationRef::from_number(made_by)]
                .class_ill_formed &&
            instantiations[InstantiationRef::from_number(made_by)].failed_in ==
                current_declaration)
            return ill_formed(n,
                              "member access on a class specialization whose "
                              "instantiation is ill-formed",
                              "temp.inst");
        /* a class whose definition was not analysed */
        if (made_by &&
            instantiations[InstantiationRef::from_number(made_by)].has_failure)
            return not_supported_caused_by(
                n, "class.pre",
                "member access on a class whose instantiation failed",
                instantiations[InstantiationRef::from_number(made_by)].failure);
        return not_supported_because(
            n, "class.pre",
            "member access on a class type whose entity is not a class");
    }
    /* a specialization whose definition could not be analysed is no
       incomplete class */
    if (!entity_table[c].details().size && entity_table[c].instantiation &&
        instantiations[entity_table[c].instantiation].has_failure)
        return not_supported_caused_by(
            n, "temp.inst",
            "member access on a class whose instantiation failed",
            instantiations[entity_table[c].instantiation].failure);
    /* [expr.ref]/4: "unless the class member access appears in the
       definition of that class": after this in a member's declarator
       ([expr.prim.this]/2) the members declared so far are found */
    bool declarator_of_class =
        !entity_table[c].details().size && entity_table[c].defined &&
        in_declarator_with_this() && c == scope_of(function_state.this_class);
    bool in_definition = false;
    for (sema::Scope d = scope_of(defining_class);
         !d.is_global() && !in_definition; d = entity_table[d].enclosing)
        if (d == c)
            in_definition = true;
    if (!entity_table[c].details().size && entity_table[c].defined &&
        in_definition && !declarator_of_class)
        /* [expr.ref]/4: in the definition of the class, a complete-class
           context ([class.mem]/6) whose layout is not known yet */
        return not_supported_because(
            n, "expr.ref",
            "a member access of the class being defined before its layout");
    if (!entity_table[c].details().size && !declarator_of_class)
        return ill_formed(n,
                          "the class type shall be complete unless the class "
                          "member access appears in the definition of that "
                          "class",
                          "expr.ref");
    if (conversion_id) {
        Optional<sema::Class> written_class;
        if (qual_class && qual_class->index() != c.index()) {
            VTRY(br, to_base(member.first_token(), qual_class->to_class(), m,
                             true, true));
        }
        if (qual_class)
            written_class = c;
        bool ambiguous = false, unknown = false;
        const Optional<sema::Function> f = conversion_function_for(
            m, conversion_target, true, ambiguous, unknown);
        /* [class.conv.fct], [class.member.lookup]: the name is a
           conversion function of exactly that type, of the class or a
           base; with no template among them, none of that type is no
           member (clang: "no member named 'operator long'") */
        OwnedArray<sema::Function> visible;
        OwnedArray<sema::Declared> visible_templates;
        const sema::Class cls = c;
        bool named =
            !visible_conversion_functions(cls, visible, visible_templates) ||
            !visible_templates.empty();
        for (sema::Function v : visible)
            if (signature(v).result() == conversion_target)
                named = true;
        /* ([impl.clang] a class kept with an ill-formed member function may
           lack that member, which clang keeps) */
        for (sema::Class kept : classes_kept_ill_formed)
            if (kept == c || derived_from(cls, kept))
                named = true;
        if (!named)
            return ill_formed(n,
                              "a conversion-function-id names a member: "
                              "the class has no conversion function to "
                              "that type",
                              "class.conv.fct");
        if (unknown || ambiguous || !f ||
            signature(index_of(f)).result() != conversion_target)
            return not_supported_because(n, "expr.ref",
                                         "a conversion function name with no "
                                         "single exactly matching function");
        VTRY_SET(r, need_specialization_definition(n, *f));
        return member_access(member.first_token(), declared_of(index_of(f)), m,
                             written_class);
    }
    Optional<sema::Scope> lookup_class = optional_scope(c);
    if (qual_class) {
        if (qual_class->index() != c.index()) {
            VTRY(br, to_base(name, qual_class->to_class(), m, true, true));
        }
        lookup_class = qual_class;
    }
    if (tokens.identifier(name) ==
        operator_name(PreprocessingOpOrPunc::Equal)) {
        VTRY_SET(r, named_assignment_operators(lookup_class->to_class(), n));
    }
    bool ambiguous = false;
    const sema::Class lookup_class_class = lookup_class->to_class();
    const MemberFound member_found = class_member_found(
        lookup_class_class, tokens.identifier(name), ambiguous);
    const Optional<sema::Declared> e = member_found.declared;
    if (ambiguous &&
        proven_member_ambiguity(lookup_class_class, tokens.identifier(name),
                                LookupFilter::Any))
        return ambiguous_member_name(name);
    if (ambiguous)
        return not_supported_because(n, "class.member.lookup",
                                     "an ambiguous member name");
    if (e && (entity_table[*e].kind == Entity::Kind::None ||
              entity_table[*e].details().member_templates)) {
        if (TemplateRef vt = variable_template_of(e)) {
            SyntaxElement id = member_template_id(n);
            if (id.is(SyntaxKind::SimpleTemplateId, SyntaxKind::TemplateId))
                return variable_template_id_of(id, vt, m);
        }
        /* [temp.mem]/1: member function templates, called: the call
           deduces their arguments (member_template_call), with the
           functions of the name ([temp.mem]/2) */
        if (name == callee && member_templates_of(e)) {
            member_template_name = e;
            member_template_object = m;
            member_template_through = 0;
            if (qual_class)
                member_template_through = c.index();
            member_template_written.clear();
            member_template_written_at = 0;
            SyntaxElement id = member_template_id(n);
            if (id.is(SyntaxKind::SimpleTemplateId, SyntaxKind::TemplateId)) {
                /* [temp.variadic]/5: an expansion among the written
                   arguments is told by member_template_candidates */
                OwnedArray<bool> expansion;
                VTRY(w, written_arguments_of(id, member_template_written,
                                             expansion));
                member_template_written_at = id;
            }
            return AnalysisResult::WellFormed;
        }
        /* [temp.arg.explicit]/4: g.f<A>, a template-id of a member
           function template naming a static member function without a
           call (every template argument written) */
        SyntaxElement written_id = member_template_id(n);
        if (name != callee && member_templates_of(e) &&
            written_id.is(SyntaxKind::SimpleTemplateId,
                          SyntaxKind::TemplateId)) {
            OwnedArray<TemplateRef> group;
            function_template_overloads(member_templates_of(e), group);
            Optional<sema::Declared> specialization;
            VTRY(sr, member_template_specialization(n, written_id, name, group,
                                                    specialization, true));
            if (entity_table[specialization].nonstatic_member)
                return not_supported_because(
                    n, "expr.ref",
                    "a non-static member function template-id without a call");
            return member_access(name, specialization.value(), m);
        }
        /* [ext:microsoft_declspec] a property, whose use has no rules */
        if (e && entity_table[*e].kind == Entity::Kind::None &&
            entity_table[*e].details().held_because[0])
            return property_use(n, *e, m);
        return ill_formed(n, "no member of this name in the class", "expr.ref");
    }
    if (e && member_template_id(n).is(SyntaxKind::SimpleTemplateId,
                                      SyntaxKind::TemplateId))
        /* a template-id of no member function template analysis knows */
        return not_supported_because(
            n, "temp.names",
            "a template-id naming a member that is not a member template");
    if (!e &&
        tokens.identifier(name) == operator_name(PreprocessingOpOrPunc::Equal))
        /* [class.copy.assign]/2: every class has a copy assignment
           operator; the implicitly-declared ones are declared here only
           when not trivial ([class.special] Example 1's
           this->A::operator=(s)) */
        return not_supported_because(
            n, "class.copy.assign",
            "naming an assignment operator that has not been declared");
    if (!e)
        return ill_formed_at_token(name,
                                   "the id-expression shall name a member "
                                   "of the class",
                                   "expr.ref");
    Optional<sema::Class> written_class;
    if (qual_class)
        written_class = c;
    return member_access(name, *e, m, written_class, member_found.bound_in,
                         member_found.reachable_in);
}

/* whether class inner is a member (at any depth) of class outer */
bool SemanticAnalysis::lexically_enclosed_in(sema::Class inner,
                                             sema::Class outer) const
{
    for (sema::Scope c = inner.enclosing(); !c.is_global(); c = c.parent())
        if (c == outer)
            return true;
    return false;
}

/* [ext:clang_ext_vector_type] v.x: one element of an ext_vector_type
   vector, named by x y z w, r g b a or s followed by its hexadecimal
   index (s0 ... sF), the vector's lane as v[i] is; a name of several
   elements (v.xy, v.hi) is a vector: not yet */
AnalysisResult SemanticAnalysis::ext_vector_component(SyntaxRef n,
                                                      TokenIndex name,
                                                      ExpressionMeaning &m)
{
    size_t length = 0;
    const char *text = identifier_text(tokens.identifier(name), &length);
    const char *xyzw = "xyzw", *rgba = "rgba";
    int64_t index = -1;
    if (length == 1) {
        for (int64_t k = 0; k < 4; k++)
            if (text[0] == xyzw[k] || text[0] == rgba[k])
                index = k;
    } else if (length == 2 && (text[0] == 's' || text[0] == 'S')) {
        char d = text[1];
        if (d >= '0' && d <= '9')
            index = d - '0';
        else if (d >= 'a' && d <= 'f')
            index = d - 'a' + 10;
        else if (d >= 'A' && d <= 'F')
            index = d - 'A' + 10;
    }
    if (index < 0)
        return ext_vector_components(n, name, text, length, m);
    const struct Type vector = type_table[m.type.unqualified()];
    if (static_cast<uint64_t>(index) >= vector.bound)
        return ill_formed_at_token(name,
                                   "a vector component access beyond the "
                                   "vector's elements",
                                   "ext.clang");
    /* (clang: an element of a vector rvalue is a prvalue here, unlike
       v[i]'s xvalue) */
    bool object = m.category == ValueCategory::Lvalue;
    if (!object) {
        VTRY(r, operand_value(n, m));
    }
    ExpressionMeaning i;
    i.type = QualifiedType::make(type_table.fundamental(FundamentalType::Int),
                                 cv_none);
    i.category = ValueCategory::Prvalue;
    i.evaluation = Constness::Constant;
    i.value = static_cast<uint64_t>(index);
    i.node = expression_node(SemanticNode::Kind::Constant, i, name);
    ExpressionMeaning lane;
    lane.type = QualifiedType::make(vector.operand.unqualified(), m.type.cv());
    lane.category = ValueCategory::Prvalue;
    if (object)
        lane.category = ValueCategory::Lvalue;
    lane.evaluation = Constness::Unknown;
    lane.beyond_integral_constant = true;
    lane.node = expression_node(SemanticNode::Kind::Subscript, lane,
                                n.first_token(), m.node, i.node);
    m = lane;
    return AnalysisResult::WellFormed;
}

/* [ext:clang_ext_vector_type] the index of lane name c of a swizzle in
   the set xyzw or rgba (set 0 or 1), or -1 */
static int64_t swizzle_lane(char c, int set)
{
    const char *names = "xyzw";
    if (set)
        names = "rgba";
    for (int64_t k = 0; k < 4; k++)
        if (c == names[k])
            return k;
    return -1;
}

/* whether op modifies its operand (=, a compound assignment, ++, --):
   a swizzle followed by it is assigned */
static bool modifying_operator(PreprocessingOpOrPunc op)
{
    switch (op) {
    case PreprocessingOpOrPunc::Equal:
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
    case PreprocessingOpOrPunc::PlusPlus:
    case PreprocessingOpOrPunc::MinusMinus:
        return true;
    default:
        return false;
    }
}

/* whether the length bytes at text spell word */
static bool spelled(const char *text, size_t length, const char *word)
{
    return strlen(word) == length && !memcmp(text, word, length);
}

/* ... v.xy, v.s01, v.hi: a vector of the elements named, in order (all
   from one set: x y z w, r g b a, or s/S and hexadecimal indices; hi,
   lo, even and odd the halves), the vector shuffled with itself as
   __builtin_shufflevector(v, v, ...) does.  As the left operand of an
   assignment it designates the elements themselves: not yet */
AnalysisResult SemanticAnalysis::ext_vector_components(SyntaxRef n,
                                                       TokenIndex name,
                                                       const char *text,
                                                       size_t length,
                                                       ExpressionMeaning &m)
{
    const struct Type vector = type_table[m.type.unqualified()];
    OwnedArray<int64_t> lanes;
    bool known = length > 1;
    bool hi = spelled(text, length, "hi"), lo = spelled(text, length, "lo"),
         even = spelled(text, length, "even"),
         odd = spelled(text, length, "odd");
    if (known && (text[0] == 's' || text[0] == 'S')) {
        for (size_t k = 1; k < length; k++) {
            char d = text[k];
            int64_t v = -1;
            if (d >= '0' && d <= '9')
                v = d - '0';
            else if (d >= 'a' && d <= 'f')
                v = d - 'a' + 10;
            else if (d >= 'A' && d <= 'F')
                v = d - 'A' + 10;
            known = known && v >= 0;
            lanes.append(v);
        }
    } else if (known && (hi || lo || even || odd)) {
        /* (of an even number of elements: halves of others are padded) */
        known = vector.bound % 2 == 0;
        for (uint64_t k = 0; known && k < vector.bound / 2; k++) {
            uint64_t v = k;
            if (hi)
                v = k + vector.bound / 2;
            else if (even)
                v = 2 * k;
            else if (odd)
                v = 2 * k + 1;
            lanes.append(static_cast<int64_t>(v));
        }
    } else if (known) {
        int set = 0;
        if (swizzle_lane(text[0], 0) < 0)
            set = 1;
        for (size_t k = 0; k < length; k++) {
            int64_t v = swizzle_lane(text[k], set);
            known = known && v >= 0;
            lanes.append(v);
        }
    }
    /* (before an assignment, or after ++, -- or &: its elements
       designated) */
    TokenIndex after = n.end_token(), before = n.first_token();
    bool assigned = !tokens.at_end(after) &&
                    tokens[after].kind == TokenKind::OperatorOrPunctuator &&
                    modifying_operator(preprocessing_op_or_punc_primary(
                        tokens[after].op_or_punc));
    if (before.index() > 0 &&
        tokens[before - 1].kind == TokenKind::OperatorOrPunctuator) {
        PreprocessingOpOrPunc prior =
            preprocessing_op_or_punc_primary(tokens[before - 1].op_or_punc);
        assigned = assigned || prior == PreprocessingOpOrPunc::PlusPlus ||
                   prior == PreprocessingOpOrPunc::MinusMinus ||
                   prior == PreprocessingOpOrPunc::Ampersand;
    }
    if (!known || assigned || lanes.size() < 2)
        return not_supported_because(
            n, "ext.clang",
            "an ext_vector_type access of several or unknown elements");
    for (int64_t v : lanes)
        if (static_cast<uint64_t>(v) >= vector.bound)
            return ill_formed_at_token(name,
                                       "a vector component access beyond the "
                                       "vector's elements",
                                       "ext.clang");
    uint64_t count = lanes.size();
    if (std::popcount(count) > 1 || count * size_of_type(vector.operand) > 64)
        return not_supported_because(
            n, "ext.clang",
            "an ext_vector_type access of a non-power-of-two number of "
            "elements");
    VTRY(r, operand_value(n, m));
    OwnedArray<SemanticIndex> indices;
    for (int64_t v : lanes) {
        ExpressionMeaning i;
        i.type = QualifiedType::make(
            type_table.fundamental(FundamentalType::Int), cv_none);
        i.category = ValueCategory::Prvalue;
        i.evaluation = Constness::Constant;
        i.value = static_cast<uint64_t>(v);
        i.node = expression_node(SemanticNode::Kind::Constant, i, name);
        indices.append(i.node);
    }
    SemanticIndex whole = m.node;
    m = ExpressionMeaning();
    m.type = QualifiedType::make(
        type_table.vector_like(vector.kind, vector.operand, count), cv_none);
    m.category = ValueCategory::Prvalue;
    m.evaluation = Constness::NotConstant;
    m.beyond_integral_constant = true;
    m.node = expression_node(SemanticNode::Kind::VectorShuffle, m,
                             n.first_token(), whole, whole);
    semantics.set_list(m.node, {indices.data(), indices.size()});
    return AnalysisResult::WellFormed;
}

/* [ext:gnu_vector_size] whether m is a lane of a vector (v[i], v.x) */
bool SemanticAnalysis::vector_element(const ExpressionMeaning &m) const
{
    if (!m.node || semantics[m.node].kind != SemanticNode::Kind::Subscript)
        return false;
    SemanticIndex base =
        semantics[m.node].as<SemanticNode::Kind::Subscript>().base();
    return is_vector_kind(type_table[semantics[base].type.unqualified()].kind);
}

/*
 * [ext:microsoft_declspec] a property named by a class member access: a
 * use reads it through its get= function, an assignment to it writes it
 * through its put= function ([impl.clang] clang's pseudo-object).  A read
 * is the call of its get= function on the object (m, then the call), an
 * assignment to it the call of its put= function with the right operand
 * (the whole assignment's meaning: assignment()); a compound assignment,
 * increment or decrement is not analysed.  A
 * use that has no accessor to call, or whose accessor the class does not
 * declare, and its address are ill-formed.
 */
/* [ext:microsoft_declspec] a property's get= or put= function named,
   one non-template function of its class (none otherwise) */
Optional<sema::Function> SemanticAnalysis::property_accessor(sema::Class c,
                                                             uint32_t name)
{
    if (!name)
        return {};
    const Optional<sema::Declared> f =
        lookup_qualified(c, name, LookupFilter::Any).entity;
    if (!f || entity_table[*f].kind != Entity::Kind::Function ||
        entity_table[*f].details().next_overload ||
        entity_table[*f].template_record)
        return {};
    return function_or_none(index_of(f));
}

AnalysisResult SemanticAnalysis::property_use(SyntaxElement name,
                                              sema::Declared property,
                                              ExpressionMeaning &m)
{
    /* (a name alone is reported at its declaration, as other tokens) */
    SyntaxRef n = current_declaration;
    TokenIndex first = name.token();
    TokenIndex end = first + 1;
    if (name.is_node()) {
        n = name;
        first = n.first_token();
        end = n.end_token();
    }
    MsPropertyAccessors accessors;
    for (const MsPropertyAccessors &a : ms_properties)
        if (a.property == property)
            accessors = a;
    const sema::Class c = entity_table[property].enclosing.to_class();
    /* (the token after it: there is one, the end of the file's) */
    bool written = is_operator(tokens[end], PreprocessingOpOrPunc::Equal);
    uint32_t accessor = accessors.get;
    if (written)
        accessor = accessors.put;
    if (accessors.property && !accessor && written)
        return ill_formed(n, "no setter (put=) is defined for the property",
                          "ext.gnu");
    if (accessors.property && !accessor)
        return ill_formed(n, "no getter (get=) is defined for the property",
                          "ext.gnu");
    if (accessors.property && c.defined() &&
        !lookup_qualified(c, accessor, LookupFilter::Any).entity &&
        !lookup_qualified(c, accessor, LookupFilter::Any).unknown)
        return ill_formed(n,
                          "the property's accessor is no member of its "
                          "class",
                          "ext.gnu");
    /* a read: no assignment, increment or decrement of it */
    using Op = PreprocessingOpOrPunc;
    static constexpr auto modifying = std::to_array<Op>(
        {Op::PlusEqual, Op::MinusEqual, Op::StarEqual, Op::SlashEqual,
         Op::PercentEqual, Op::AmpersandEqual, Op::BarEqual, Op::CaretEqual,
         Op::LessLessEqual, Op::GreaterGreaterEqual, Op::PlusPlus,
         Op::MinusMinus});
    bool read = !written && c.defined();
    for (Op op : modifying)
        if (is_operator(tokens[end], op) ||
            (first.index() > 0 &&
             (op == Op::PlusPlus || op == Op::MinusMinus) &&
             is_operator(tokens[first - 1], op)))
            read = false;
    /* [impl.clang] the operand of the assignment or increment analysed
       now: the call of the put= function with the value, the right
       operand of '=' (of its type), else get()'s value with the right
       operand or 1; the result is the put= call's, a postfix
       increment's the old value */
    PropertyWrite w = property_write;
    bool operand = w.expression && c.defined() &&
                   SyntaxChild(w.operand).bits == SyntaxChild(name).bits;
    /* (a compound assignment, increment or decrement calls both) */
    if (w.expression && accessors.property && w.op != Op::Equal &&
        SyntaxChild(w.operand).bits == SyntaxChild(name).bits) {
        if (!accessors.put)
            return ill_formed(n, "no setter (put=) is defined for the property",
                              "ext.gnu");
        if (!accessors.get)
            return ill_formed(n, "no getter (get=) is defined for the property",
                              "ext.gnu");
    }
    Optional<sema::Function> setter;
    Optional<sema::Function> getter;
    if (operand) {
        const sema::Class cls = c;
        setter = property_accessor(cls, accessors.put);
        getter = property_accessor(cls, accessors.get);
    }
    if (operand && setter && w.op == Op::Equal) {
        property_write = PropertyWrite();
        property_put_left = name;
        ExpressionMeaning object = m;
        OwnedArray<SyntaxElement> arguments;
        arguments.append(w.right);
        OwnedArray<ExpressionMeaning> early;
        return bound_member_call(w.expression, *setter, object, arguments,
                                 early, m);
    }
    /* (the others name the object twice: one that is a name or this) */
    bool simple_object = name.is_token() || name.is(SyntaxKind::QualifiedId);
    if (!simple_object) {
        SyntaxElement object = first_element(n.elements());
        simple_object =
            object.is_token() && (object.is_identifier() ||
                                  object.keyword() == StandardKeyword::This);
    }
    /* (the old value is kept by nothing here: a postfix increment whose
       value an expression statement discards alone) */
    bool kept = true;
    if (w.expression && w.postfix) {
        TokenIndex before = w.expression.first_token();
        kept = before.index() > 0 &&
               is_operator(tokens[w.expression.end_token()], Op::Semicolon) &&
               (is_operator(tokens[before - 1], Op::Semicolon) ||
                is_operator(tokens[before - 1], Op::LeftBrace) ||
                is_operator(tokens[before - 1], Op::RightBrace));
    }
    if (operand && setter && getter && w.op != Op::Equal && simple_object &&
        kept) {
        property_write = PropertyWrite();
        ExpressionMeaning object = m;
        OwnedArray<SyntaxElement> none;
        OwnedArray<ExpressionMeaning> none_early;
        ExpressionMeaning got;
        VTRY(g, bound_member_call(n, *getter, object, none, none_early, got));
        ExpressionMeaning right;
        SyntaxElement at = w.right;
        Op op = Op::Plus;
        if (w.op == Op::MinusMinus)
            op = Op::Minus;
        if (w.op == Op::PlusPlus || w.op == Op::MinusMinus) {
            right = integer_constant(FundamentalType::Int, 1, first);
            at = name;
        } else {
            op = compound_assignment_operator(w.op);
            VTRY(rr, expression(w.right, right));
        }
        ExpressionMeaning value;
        VTRY(b, binary_of(w.expression, first, op, SyntaxElement(), got,
                          w.right, right, value));
        OwnedArray<SyntaxElement> arguments;
        arguments.append(at);
        OwnedArray<ExpressionMeaning> early;
        early.append(value);
        property_put_left = name;
        if (w.postfix)
            property_put_whole = w.expression;
        return bound_member_call(w.expression, *setter, object, arguments,
                                 early, m);
    }
    if (read) {
        getter = property_accessor(c, accessor);
        if (getter) {
            ExpressionMeaning object = m;
            OwnedArray<SyntaxElement> arguments;
            OwnedArray<ExpressionMeaning> early;
            return bound_member_call(n, *getter, object, arguments, early, m);
        }
    }
    return not_supported_because(n, "ext.gnu",
                                 "a use of a __declspec property");
}

} // namespace cplusplus
