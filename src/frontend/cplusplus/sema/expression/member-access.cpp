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
analysis_result semantic_analysis::this_pointer(token_index t,
                                                expression_meaning &m)
{
    if (current_lambda())
        return captured_this(t, m);
    return function_this(t, m);
}

/* [expr.prim.this]/3: the class defined now (no closure type) is local to
   a member function of this's class, whose this its member declarations
   are not inside: its enclosing scopes reach a function before that
   class */
bool semantic_analysis::this_outside_local_class() const
{
    entity_index e = function_state.this_entity;
    if (!e || !defining_class || entity_table[defining_class].details().lambda)
        return false;
    const struct type &pointee =
        type_table[type_table[entity_table[e].type.unqualified()]
                       .operand.unqualified()];
    if (pointee.kind != type::Kind::class_type ||
        pointee.entity == defining_class)
        return false;
    for (entity_index s = entity_table[defining_class].enclosing; s;
         s = entity_table[s].enclosing) {
        if (entity_table[s].kind == entity::Kind::function)
            return entity_table[s].enclosing == pointee.entity;
        if (s == pointee.entity)
            return false;
    }
    return false;
}

/* this in the function analysed now, its own (a lambda's function call
   operator's: its closure object's address) */
analysis_result semantic_analysis::function_this(token_index t,
                                                 expression_meaning &m)
{
    entity_index e = function_state.this_entity;
    /* a generic lambda's specialization: its lambda-declarator analysed
       again, away from the member function the lambda-expression is in,
       whose this it names ([expr.prim.this]/2); in an unevaluated operand
       (decltype(f(this))) only its type matters */
    qualified_type unbound = specializing_lambda_this;
    if (in_declarator_with_this())
        unbound = declarator_this;
    if (!e && unevaluated && unbound.unqualified()) {
        m = expression_meaning();
        m.category = value_category::prvalue;
        m.type = unbound;
        m.evaluation = constness::not_constant;
        /* never evaluated: a leaf that only has the type */
        m.node = expression_node(semantic_node::Kind::constant, m, t, 0);
        return analysis_result::well_formed;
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
    if (entity_table[e].argument_bound)
        argument_named = true;
    m = expression_meaning();
    m.category = value_category::lvalue;
    m.type = entity_table[e].type;
    m.entity = e;
    m.evaluation = constness::not_constant;
    m.node = expression_node(semantic_node::Kind::entity, m, t, e.index());
    analysis_result r = operand_value(current_declaration, m);
    m.evaluation = constness::not_constant;
    return r;
}

/* [expr.unary.op]/1: "The unary * operator performs indirection: the
   expression to which it is applied shall be a pointer to an object type
   ... and the result is an lvalue referring to the object" */
analysis_result semantic_analysis::this_object(token_index t,
                                               expression_meaning &m, bool own)
{
    analysis_result r = analysis_result::well_formed;
    if (own)
        r = function_this(t, m);
    else
        VTRY_SET(r, this_pointer(t, m));
    m.type = type_table[m.type.unqualified()].operand;
    m.category = value_category::lvalue;
    m.evaluation = constness::not_constant;
    m.entity = 0;
    m.node = expression_node(semantic_node::Kind::indirection, m, t, m.node);
    return analysis_result::well_formed;
}

/* [dcl.init]/8: whether the value-initialization of the class is its
   zero-initialization alone: no constructor to call, of it, a base class or
   a member */
bool semantic_analysis::trivial_zero_initialized(entity_index c)
{
    bool known = true;
    if (!trivial_default_constructor(c, known) || !known)
        return false;
    const entity &k = entity_table[c];
    for (entity_index member_index : members_of(k)) {
        const entity &m = entity_table[member_index];
        if (m.kind != entity::Kind::variable || !m.nonstatic_member)
            continue;
        const struct type &t = type_table[m.type.unqualified()];
        if (t.kind == type::Kind::class_type &&
            !trivial_zero_initialized(t.entity))
            return false;
    }
    return true;
}

/* [over.call.func]: the token t names the function called, and e begins
   an overload set */
bool semantic_analysis::overload_set_called(token_index t, entity_index e) const
{
    return t == overloaded_callee &&
           entity_table[e].kind == entity::Kind::function &&
           entity_table[e].details().next_overload;
}

/*
 * [expr.ref]/6.2 and /6.3: the member e of the object m, a glvalue (or a
 * prvalue, materialized: [basic.lval]/7) of the member's class.
 */
analysis_result semantic_analysis::member_access(token_index at, entity_index e,
                                                 expression_meaning &m,
                                                 entity_index written_class)
{
    /* the data member's name is a use of it, for vref's bindings */
    if (keep_instantiation_uses && at &&
        entity_table[e].kind == entity::Kind::variable &&
        latest_use(at) == name_uses.size())
        used(at, e);
    /* E1.E2 names no structured binding, whatever E1 does */
    m.binding = 0;
    entity_index object_class = type_table[m.type.unqualified()].entity;
    entity_index through =
        entity_table[entity_table[e].enclosing].details().anonymous_object;
    if (entity_table[e].nonstatic_member && through &&
        entity_table[through].nonstatic_member) {
        /* [class.union.anon]/1: a member of an anonymous union, of its
           unnamed object (one of a namespace or block, an anonymous union
           variable, is the object m already) */
        VTRY(r, member_access(at, through, m));
        object_class = type_table[m.type.unqualified()].entity;
    }
    /* [class.temporary]/2: a member function called on one, a static
       member, or a member of a value-initialized temporary (the evaluator
       has no rule for zero-initialization before a non-constexpr
       constructor) in a namespace-scope initializer: not analysed; a
       data member of an initializer list's temporary is analysed (the
       temporary is the initializer's own, destroyed with it); one in
       a constant expression's evaluation only (constant_only) is, and one
       in an unevaluated operand, which makes no temporary ([expr.context]/1) */
    if (aggregate_prvalue(m) && !at_block_scope() && !unevaluated &&
        (entity_table[e].kind != entity::Kind::variable ||
         !entity_table[e].nonstatic_member ||
         entity_table[e].enclosing != object_class ||
         (semantics[m.node].kind == semantic_node::Kind::zero &&
          !trivial_zero_initialized(object_class)))) {
        if (constant_only) {
            constant_only_temporaries++;
        } else {
            return not_supported_because(
                current_declaration, "class.temporary",
                "a member of an aggregate prvalue at namespace scope");
        }
    }
    /* [class.access]/4: of an overloaded function called, "access control
       is applied to the function selected by overload resolution"
       (call_function), not to the name's first declaration */
    /* [class.protected]/1: the object expression's class, not that of
       the base subobject a qualified name converted it to */
    entity_index accessed_through = object_class;
    if (written_class)
        accessed_through = written_class;
    if (!overload_set_called(at, e) && !accessible(e, accessed_through))
        /* [class.access]/1.1: "private; that is, its name can be used only
           by members and friends of the class in which it is declared" */
        return ill_formed_at_token(at,
                                   "a private or protected member's name can "
                                   "be used only by members and friends of "
                                   "the class in which it is declared",
                                   "class.access");
    /* a copy: a node's types are completed ([temp.inst]/2), and what that
       instantiates moves the entities */
    const entity x = entity_table[e];
    /* [class.conv.fct]/1: a conversion function is named by its target type
       (conversion_function_for found the one of the type): the function
       itself, not the set of the class's conversion functions */
    entity_index next_overload = x.details().next_overload;
    if (x.conversion_function)
        next_overload = entity_index();
    /* [namespace.udecl]/1: a set whose functions using-declarations
       brought from different bases is called on the object as it is: the
       call converts it to the class of the function chosen (call_with) */
    bool from_several_classes = false;
    if (x.kind == entity::Kind::function && next_overload &&
        at == overloaded_callee) {
        owned_array<entity_index> set;
        overload_set(e, set);
        for (entity_index f : set)
            if (entity_table[f].enclosing != entity_table[set[0]].enclosing)
                from_several_classes = true;
    }
    if (x.nonstatic_member && x.enclosing != object_class &&
        !from_several_classes) {
        /* [class.derived]/1: a member of a base class, of the base class
           subobject (accessible() above already checked access to the member
           through object_class, including public using-declarations of private
           base members, [class.access.base]/5) */
        VTRY(r, to_base(at, x.enclosing, m, false, true));
    }
    if (x.kind == entity::Kind::variable && x.nonstatic_member) {
        /* [expr.ref]/6.2: "If E2 is a non-static data member and the type
           of E1 is "cq1 vq1 X", and the type of E2 is "cq2 vq2 T", the
           expression designates the corresponding member subobject of the
           object designated by the first expression.  If E1 is an lvalue,
           then E1.E2 is an lvalue; otherwise E1.E2 is an xvalue. ... The
           type of E1.E2 is "cq12 vq12 T"." */
        uint32_t object = m.node;
        /* "If E2 is declared to be a mutable member, then the type of E1.E2
           is vq12 T" */
        Qualifiers object_cv = m.type.cv();
        if (x.mutable_member)
            object_cv -= cv_const;
        Qualifiers cv = object_cv | x.type.cv();
        expression_meaning result;
        result.type = qualified_type::make(x.type.unqualified(), cv);
        /* an array's cv-qualifiers are its elements' ([basic.type.qualifier]/3) */
        if (type_table[x.type.unqualified()].kind == type::Kind::array)
            result.type = add_cv(x.type, object_cv);
        result.category = value_category::xvalue;
        if (m.category == value_category::lvalue)
            result.category = value_category::lvalue;
        const struct type &declared = type_table[x.type.unqualified()];
        if (declared.kind == type::Kind::lvalue_reference ||
            declared.kind == type::Kind::rvalue_reference) {
            /* [expr.ref]/6.1: "If E2 is declared to have type "reference
               to T", then E1.E2 is an lvalue of type T." */
            result.type = declared.operand;
            result.category = value_category::lvalue;
        }
        result.evaluation = constness::unknown;
        if (m.evaluation == constness::not_constant && !aggregate_prvalue(m))
            result.evaluation = constness::not_constant;
        result.node = expression_node(semantic_node::Kind::member, result, at,
                                      object, e.index());
        /* [expr.ref]/6.2: "If E2 is a bit-field, E1.E2 is a bit-field." */
        if (x.bit_field)
            result.bit_field_width = x.details().bit_width;
        m = result;
        return analysis_result::well_formed;
    }
    /* [over.match.funcs]/2, /4: a set that begins with a static member
       function and has a non-static one is resolved with the object as the
       implied object argument (a static one is considered to match any
       object) */
    bool mixed_set = false;
    if (x.kind == entity::Kind::function && !x.nonstatic_member &&
        at == overloaded_callee)
        for (entity_index overload : overloads_of(next_overload))
            if (entity_table[overload].nonstatic_member ||
                entity_table[overload].explicit_object)
                mixed_set = true;
    /* [over.match.funcs]/4 (C++23): the object expression of an explicit
       object member function is its first argument: bound as one's
       object is, the call turns it into the argument (call_candidates) */
    bool explicit_object =
        x.kind == entity::Kind::function && x.explicit_object;
    /* [over.call.func]: a set of static member functions alone, called
       through an object, is resolved like a mixed one */
    bool static_set = x.kind == entity::Kind::function && next_overload &&
                      at == overloaded_callee;
    if (x.kind == entity::Kind::function &&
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
        if (next_overload && at != overloaded_callee)
            return not_supported_because(
                current_declaration, "over.over",
                "an overloaded member function named without a call");
        if (!next_overload) {
            /* [dcl.fct.def.delete]/2 */
            VTRY(r, deleted_use(at, e));
        }
        if (m.type.cv().without(x.member_cv) && !next_overload &&
            !explicit_object)
            return ill_formed_at_token(at,
                                       "a member function can be called on "
                                       "an object expression only if its "
                                       "cv-qualifier-seq is the same as or "
                                       "more cv-qualified than the object's",
                                       "class.this");
        expression_meaning address;
        address.type =
            qualified_type::make(type_table.pointer_to(m.type), cv_none);
        address.category = value_category::prvalue;
        address.evaluation = constness::not_constant;
        address.node =
            expression_node(semantic_node::Kind::address, address, at, m.node);
        /* (an overload set's: the call deduces the function it chooses) */
        for (entity_index fn = e; fn && !next_overload;
             fn = entity_table[fn].details().next_overload)
            if (contains_placeholder(
                    type_table[entity_table[fn].type.unqualified()].operand))
                deduce_member_body_now(fn);
        expression_meaning result;
        result.type = entity_table[e].type;
        result.category = value_category::prvalue;
        result.evaluation = constness::not_constant;
        result.node =
            expression_node(semantic_node::Kind::bound_member_function, result,
                            at, address.node, e.index());
        /* the class of the object expression as written, before the
           conversion to the member's class above: [class.protected]/1's
           check of the function chosen is made against it */
        semantics[result.node].c = accessed_through.index();
        m = result;
        return analysis_result::well_formed;
    }
    if ((x.kind == entity::Kind::variable || x.kind == entity::Kind::function ||
         x.kind == entity::Kind::enumerator) &&
        !x.nonstatic_member && !x.details().next_overload) {
        /* [expr.ref]/6.1: "If E2 is a static data member and the type of E2
           is T, then E1.E2 is an lvalue; the expression designates the named
           member of the class."  /6.3.1: "If it refers to a static member
           function and the type of E2 is "function of parameter-type-list
           returning T", then E1.E2 is an lvalue; the expression designates
           the static member function."  /1: "The postfix expression before
           the dot or arrow is evaluated", first, as a comma's left operand */
        uint32_t object = m.node;
        constness object_evaluation = m.evaluation;
        expression_meaning result;
        /* [impl.clang] with -fms-compatibility, clang takes a member enumerator named
           through an object that is no constant as a constant (s->E in an
           array bound): not analysed */
        if (x.kind == entity::Kind::enumerator &&
            object_evaluation != constness::constant &&
            tokens.files.behavior.microsoft_compatibility)
            return not_supported_because(current_declaration, "expr.ref",
                                         "an enumerator through a non-constant "
                                         "object in Microsoft mode");
        VTRY(r, named_entity(at, e, result));
        if (object_evaluation != constness::constant &&
            result.evaluation != constness::not_constant)
            result.evaluation = constness::unknown;
        result.entity = 0;
        result.node = expression_node(semantic_node::Kind::comma, result, at,
                                      object, result.node);
        m = result;
        return analysis_result::well_formed;
    }
    /* a type, an enumerator, an overloaded static member function */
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
analysis_result semantic_analysis::implicit_member_access(token_index at,
                                                          entity_index e,
                                                          expression_meaning &m,
                                                          entity_index naming)
{
    bool ambiguous = false;
    /* [class.union.anon]/1: a member of an anonymous union is one of the
       class whose member its unnamed object is */
    entity_index member_of = entity_table[e].enclosing;
    while (entity_table[member_of].details().anonymous_object) {
        entity_index object =
            entity_table[member_of].details().anonymous_object;
        if (!entity_table[object].nonstatic_member) {
            /* [class.union.anon]/1, /3: "an anonymous union variable" (of
               a namespace, static, or of a block, automatic): the name
               designates a member of that variable, no this needed */
            expression_meaning variable;
            VTRY(r, named_entity(at, object, variable, false));
            VTRY_SET(r, member_access(at, e, variable));
            m = variable;
            return analysis_result::well_formed;
        }
        member_of = entity_table[object].enclosing;
    }
    entity_index cls = current_class();
    if (!cls)
        cls = defining_class;
    bool of_current =
        cls && (member_of == cls || base_step(cls, member_of, ambiguous));
    expression_meaning object;
    /* (a local class's member declaration has no this: [expr.prim.this]/3) */
    if ((!has_this_object() || !of_current || this_outside_local_class()) &&
        unevaluated && entity_table[e].kind == entity::Kind::variable &&
        entity_table[e].nonstatic_member) {
        /* (C++11's N2253 allows a non-static data member in an unevaluated
           operand; before it clang's "invalid use of non-static data
           member") */
        if (tokens.files.behavior.edition < standard_edition::cplusplus_11)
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
        object.type = entity_table[member_of].type;
        object.category = value_category::lvalue;
        object.evaluation = constness::not_constant;
        object.node =
            expression_node(semantic_node::Kind::indirection, object, at, 0);
        VTRY(r, member_access(at, e, object));
        m = object;
        return analysis_result::well_formed;
    }
    if ((!function_state.this_entity && !in_declarator_with_this()) ||
        !of_current) {
        /* [class.static.mfct]/1: an overload set containing both non-static
           and static member functions can still be called without `this`
           (overload resolution selects the static overloads) */
        if (entity_table[e].kind == entity::Kind::function) {
            entity_index static_fn = 0;
            for (entity_index o : overloads_of(e))
                if (!entity_table[o].nonstatic_member) {
                    static_fn = o;
                    break;
                }
            if (static_fn) {
                m.type = entity_table[static_fn].type;
                m.category = value_category::lvalue;
                m.evaluation = constness::constant;
                m.entity = static_fn;
                m.node = expression_node(semantic_node::Kind::entity, m, at,
                                         static_fn.index());
                return analysis_result::well_formed;
            }
        }
        /* [over.call.func]/3: without this "a contrived object" is the
           implied one, and a non-static member selected with it makes the
           call ill-formed */
        if (declarator_static_member && unevaluated && of_current &&
            entity_table[e].kind == entity::Kind::function)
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
            entity_table[e].kind == entity::Kind::variable &&
            entity_table[e].nonstatic_member && cls &&
            !entity_table[cls].details().lambda &&
            lexically_enclosed_in(cls, member_of))
            return ill_formed_at_token(
                at,
                "a non-static data member can be used only as part of a "
                "class member access, to form a pointer to member, or in an "
                "unevaluated operand",
                "expr.prim.id");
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
    entity_index written_class = {};
    if (naming && naming != member_of &&
        type_table[object.type.unqualified()].entity != naming) {
        bool through_ambiguous = false;
        bool member_ambiguous = false;
        if (base_step(type_table[object.type.unqualified()].entity, naming,
                      through_ambiguous) &&
            !through_ambiguous &&
            base_step(naming, member_of, member_ambiguous) &&
            !member_ambiguous) {
            /* ([class.protected]/1: access is checked against the class
               of *this) */
            written_class = type_table[object.type.unqualified()].entity;
            scoped_value<bool> to_naming(implicit_member_object, true);
            VTRY_SET(r, to_base(at, naming, object, false, true));
        }
    }
    scoped_value<bool> through_this(implicit_member_object, true);
    VTRY_SET(r, member_access(at, e, object, written_class));
    m = object;
    return analysis_result::well_formed;
}

/* the simple-template-id of E1.f<T> and E1.template f<T>, else nothing */
SyntaxElement semantic_analysis::member_template_id(SyntaxRef n) const
{
    SyntaxElement id;
    if (n.size() == 3)
        id = n[2];
    else if (n.size() == 4 && n[2].is(standard_keyword::template_))
        id = n[3];
    if (id.is(syntax_kind::qualified_id) && id.size() >= 2)
        id = id.back();
    if (id.simple_template_id().template_name())
        return id;
    if (id.is(syntax_kind::template_id) && id.size() >= 3 &&
        id[0].operator_function_id())
        return id;
    return SyntaxElement{};
}

/*
 * [expr.ref]/1-/2: the object expression of E1.E2 and E1->E2, analysed as
 * the glvalue of the object (E1->E2 is "(*(E1)).E2").  A pseudo-destructor's
 * is of scalar type ([expr.ref]/3: scalar_allowed), another's of class type
 * (/4).
 */
analysis_result semantic_analysis::member_object(SyntaxRef n, bool arrow,
                                                 bool scalar_allowed,
                                                 expression_meaning &m)
{
    /* (the call's callee name, which analysing the object expression's
       calls changes) */
    token_index callee = overloaded_callee;
    VTRY(r, expression(n[0], m));
    /* (a call in the object expression left it unset) */
    overloaded_callee = callee;
    /* [over.ref]/1: "An expression x->m is interpreted as
       (x.operator->())->m for a class object x of type T if T::operator->()
       exists and if the operator is selected as the best match function by
       the overload resolution mechanism", again while the result is one */
    for (unsigned depth = 0; arrow; depth++) {
        if (type_table[m.type.unqualified()].kind != type::Kind::class_type)
            break;
        if (depth == 16)
            /* a chain of operator-> this long, or a cycle */
            return not_supported_because(n, "over.ref",
                                         "an operator-> chain deeper than 16");
        bool handled = false;
        VTRY_SET(r, unary_operator_function(n, n[1].token(),
                                            preprocessing_op_or_punc::ARROW,
                                            false, n[0], m, handled));
        if (!handled)
            break;
    }
    if (arrow) {
        VTRY_SET(r, operand_value(n, m));
        const struct type pointer = type_table[m.type.unqualified()];
        if (pointer.kind != type::Kind::pointer ||
            (!scalar_allowed &&
             type_table[pointer.operand.unqualified()].kind !=
                 type::Kind::class_type)) {
            if (fundamental_of(m.type) == fundamental_type::none &&
                pointer.kind != type::Kind::pointer)
                return ill_formed(n,
                                  "-> on an operand that is no pointer or "
                                  "class with operator->",
                                  "expr.ref");
            /* [ext:clang_ext_vector_type]: v->xy, an element access of a
               vector, is not analysed */
            if (pointer.kind == type::Kind::pointer &&
                (type_table[pointer.operand.unqualified()].kind ==
                     type::Kind::ext_vector ||
                 type_table[pointer.operand.unqualified()].kind ==
                     type::Kind::vector))
                return not_supported_because(
                    n, "ext.clang",
                    "member access through a pointer to a vector type");
            return ill_formed_at_token(n[1].token(),
                                       "the first expression of -> shall be a "
                                       "pointer to a class",
                                       "expr.ref");
        }
        m.type = pointer.operand;
        m.category = value_category::lvalue;
        if (m.evaluation != constness::not_constant)
            m.evaluation = constness::unknown;
        m.node = expression_node(semantic_node::Kind::indirection, m,
                                 n.first_token(), m.node);
    }
    return analysis_result::well_formed;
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
analysis_result semantic_analysis::member_reference(SyntaxRef n,
                                                    expression_meaning &m)
{
    bool arrow = n[1].is(preprocessing_op_or_punc::ARROW);
    token_index name = 0;
    entity_index qual_class = 0;
    SyntaxElement qualifier;
    bool conversion_id = false;
    qualified_type conversion_target;
    if (n[2].is_identifier()) {
        name = n[2].token();
    } else if (n[2].is(syntax_kind::qualified_id) && n[2].size() >= 2 &&
               n[2][0].is(syntax_kind::nested_name_specifier)) {
        /* [expr.ref]/4: E1.B::m or E1->B::m (B looked up once the object's
           class is known, [basic.lookup.classref]) */
        qualifier = n[2][0];
        SyntaxElement rhs = n[2].back();
        if (rhs.is_identifier()) {
            name = rhs.token();
        } else if (SyntaxElement t = rhs.simple_template_id().template_name()) {
            name = t.token();
        } else if (auto function = rhs.operator_function_id()) {
            declarator_meaning function_name;
            VTRY(r, operator_function_id(function, function_name));
            name = function_name.id;
        } else if (rhs.is(syntax_kind::conversion_function_id)) {
            /* [class.conv.fct]/1: E1.B::operator T */
            VTRY(r, conversion_type(rhs, conversion_target));
            conversion_id = true;
        } else {
            return not_supported_because(
                n, "expr.ref",
                "a template keyword member name of an unhandled form");
        }
    } else if (SyntaxElement id = member_template_id(n); id.is(
                   syntax_kind::simple_template_id, syntax_kind::template_id)) {
        /* [temp.names]/4: x.f<T>, x.template f<T>, x.operator()<T> */
        if (id[0].is_identifier()) {
            name = id[0].token();
        } else if (auto function = id[0].operator_function_id()) {
            declarator_meaning function_name;
            VTRY(r, operator_function_id(function, function_name));
            name = function_name.id;
        }
    } else if (auto function = n[2].operator_function_id()) {
        /* [over.oper]/1: x.operator->() names the member operator
           function: the keyword's token takes the operator's name */
        declarator_meaning function_name;
        VTRY(r, operator_function_id(function, function_name));
        name = function_name.id;
    } else if (destructor_id(n[2])) {
        /* [expr.prim.id.dtor]/2: a destructor's name can be the callee of
           a call only (a parenthesized one is not analysed) */
        return not_supported_because(
            n, "expr.prim.id.dtor",
            "a destructor name in a member access that is not called");
    } else if (n[2].is(syntax_kind::conversion_function_id)) {
        /* [class.conv.fct]/1, [temp.mem]/5: explicit call to a conversion
           function or conversion function template (a.operator T()) */
        VTRY(r, conversion_type(n[2], conversion_target));
        conversion_id = true;
    } else {
        /* template, a qualified-id, a conversion function's or a literal
           operator's */
        return not_supported_because(n, "expr.ref",
                                     "a member name of an unhandled form");
    }
    /* (the call's callee name: member_object leaves it as it was) */
    token_index callee = overloaded_callee;
    VTRY(r, member_object(n, arrow, false, m));
    const struct type object = type_table[m.type.unqualified()];
    if (object.kind != type::Kind::class_type) {
        if (fundamental_of(m.type) == fundamental_type::none &&
            object.kind != type::Kind::pointer &&
            object.kind != type::Kind::array &&
            object.kind != type::Kind::function &&
            object.kind != type::Kind::enumeration)
            return not_supported_because(
                n, "expr.ref",
                "member access on an operand of an unhandled type");
        return ill_formed_at_token(n[1].token(),
                                   "the object expression of a class member "
                                   "access shall be of class type",
                                   "expr.ref");
    }
    entity_index c = object.entity;
    /* [temp.inst]/2: a specialization named only is defined here; one
       that cannot be is no class */
    require_complete(c);
    if (qualifier) {
        /* [basic.lookup.classref]/4: the first name of the qualifier is
           looked up in the object's class as well as in the context of the
           whole expression (E1.A::m with A a member of E1's class) */
        nominated_scope qscope;
        VTRY(qr,
             nested_name_specifier(qualifier, false, false, c).into(qscope));
        if (!qscope.global && !qscope.dependent && qscope.entity &&
            entity_table[qscope.entity].kind == entity::Kind::enumeration) {
            /* [expr.ref]/6.2, [dcl.enum]/10: E1.Enum::e names the
               enumerator e, E1 evaluated first (TLI.ReciprocalEstimate::
               Disabled) */
            lookup_result found = lookup_qualified(
                qscope.entity, tokens.identifier(name), lookup_filter::any);
            if (!found.entity || found.ambiguous || found.unknown ||
                entity_table[found.entity].kind != entity::Kind::enumerator)
                return not_supported_because(n, "expr.ref",
                                             "a name in an enumeration that "
                                             "is no enumerator");
            return member_access(n[2].first_token(), found.entity, m);
        }
        require_complete(qscope.entity);
        if (qscope.global || qscope.dependent || !qscope.entity ||
            entity_table[qscope.entity].kind != entity::Kind::class_type ||
            !entity_table[qscope.entity].details().size)
            return not_supported_because(n, "expr.ref",
                                         "a qualified pseudo-member name whose "
                                         "scope is not a complete class");
        qual_class = qscope.entity;
    }
    uint32_t made_by = entity_table[c].instantiation.number();
    if (entity_table[c].kind != entity::Kind::class_type) {
        /* a class whose definition was not analysed */
        if (made_by &&
            instantiations[instantiation_ref::from_number(made_by)].has_failure)
            return not_supported_caused_by(
                n, "class.pre",
                "member access on a class whose instantiation failed",
                instantiations[instantiation_ref::from_number(made_by)]
                    .failure);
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
        in_declarator_with_this() && c == function_state.this_class;
    bool in_definition = false;
    for (entity_index d = defining_class; d && !in_definition;
         d = entity_table[d].enclosing)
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
        entity_index written_class;
        if (qual_class && qual_class != c) {
            VTRY(br, to_base(n[2].first_token(), qual_class, m, true, true));
        }
        if (qual_class)
            written_class = c;
        bool ambiguous = false, unknown = false;
        entity_index f = conversion_function_for(m, conversion_target, true,
                                                 ambiguous, unknown);
        if (unknown || ambiguous || !f ||
            type_table[entity_table[f].type.unqualified()].operand !=
                conversion_target)
            return not_supported_because(n, "expr.ref",
                                         "a conversion function name with no "
                                         "single exactly matching function");
        VTRY_SET(r, need_specialization_definition(n, f));
        return member_access(n[2].first_token(), f, m, written_class);
    }
    entity_index lookup_class = c;
    if (qual_class) {
        if (qual_class != c) {
            VTRY(br, to_base(name, qual_class, m, true, true));
        }
        lookup_class = qual_class;
    }
    if (tokens.identifier(name) ==
        operator_name(preprocessing_op_or_punc::EQUAL)) {
        VTRY_SET(r, named_assignment_operators(lookup_class, n));
    }
    bool ambiguous = false;
    entity_index e =
        class_member_lookup(lookup_class, tokens.identifier(name), ambiguous);
    if (ambiguous &&
        proven_member_ambiguity(lookup_class, tokens.identifier(name),
                                lookup_filter::any))
        return ambiguous_member_name(name);
    if (ambiguous)
        return not_supported_because(n, "class.member.lookup",
                                     "an ambiguous member name");
    if (e && (entity_table[e].kind == entity::Kind::none ||
              entity_table[e].details().member_templates)) {
        if (template_ref vt = variable_template_of(e)) {
            SyntaxElement id = member_template_id(n);
            if (id.is(syntax_kind::simple_template_id,
                      syntax_kind::template_id))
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
                member_template_through = c;
            member_template_written.clear();
            member_template_written_at = 0;
            SyntaxElement id = member_template_id(n);
            if (id.is(syntax_kind::simple_template_id,
                      syntax_kind::template_id)) {
                /* [temp.variadic]/5: an expansion among the written
                   arguments is told by member_template_candidates */
                owned_array<bool> expansion;
                VTRY(w, written_arguments_of(id, member_template_written,
                                             expansion));
                member_template_written_at = id;
            }
            return analysis_result::well_formed;
        }
        /* [temp.arg.explicit]/4: g.f<A>, a template-id of a member
           function template naming a static member function without a
           call (every template argument written) */
        SyntaxElement written_id = member_template_id(n);
        if (name != callee && member_templates_of(e) &&
            written_id.is(syntax_kind::simple_template_id,
                          syntax_kind::template_id)) {
            owned_array<template_ref> group;
            function_template_overloads(member_templates_of(e), group);
            entity_index specialization = {};
            VTRY(sr, member_template_specialization(n, written_id, name, group,
                                                    specialization));
            if (entity_table[specialization].nonstatic_member)
                return not_supported_because(
                    n, "expr.ref",
                    "a non-static member function template-id without a call");
            return member_access(name, specialization, m);
        }
        return not_supported_because(n, "over",
                                     "a member name that lookup does not find");
    }
    if (e && member_template_id(n).is(syntax_kind::simple_template_id,
                                      syntax_kind::template_id))
        /* a template-id of no member function template analysis knows */
        return not_supported_because(
            n, "temp.names",
            "a template-id naming a member that is not a member template");
    if (!e && tokens.identifier(name) ==
                  operator_name(preprocessing_op_or_punc::EQUAL))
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
    entity_index written_class = 0;
    if (qual_class)
        written_class = c;
    return member_access(name, e, m, written_class);
}

/* whether class inner is a member (at any depth) of class outer */
bool semantic_analysis::lexically_enclosed_in(entity_index inner,
                                              entity_index outer) const
{
    for (entity_index c = entity_table[inner].enclosing; c;
         c = entity_table[c].enclosing)
        if (c == outer)
            return true;
    return false;
}

} // namespace cplusplus
