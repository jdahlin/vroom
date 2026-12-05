/*
 * id-expression.cpp: [expr.prim.id] Names: the id-expression of an
 * expression, the declarator-id of [dcl.decl] and the
 * nested-name-specifier of [expr.prim.id.qual].
 *
 *     id-expression:
 *         unqualified-id
 *         qualified-id
 */
#include "../../cplusplus-internal.h"
#include "frontend/cplusplus/sema.h"
#include "frontend/cplusplus/sema/enum.h"

namespace cplusplus
{

/*
 * [expr.prim.id.unqual]/2: "The result is the entity denoted by the
 * identifier. ... Otherwise, the type of the expression is the type of the
 * result. ... The expression is an lvalue if the
 * entity is a function, variable, structured binding, data member, or
 * template parameter object and a prvalue otherwise".  Unqualified lookup
 * ([basic.lookup.unqual]) finds the declaration; a name it does not find
 * may be one a declaration analysis has no rules for declares, or a
 * function argument-dependent lookup would find ([basic.lookup.argdep]).
 */
/* whether name, looked up at t, may be declared by a declaration this
   analysis has not bound where it is looked up: a parameter of the
   function declarator analysed ([basic.scope.param]/1: in scope in its
   default arguments, attributes, noexcept-specifier and
   trailing-return-type, which are not always analysed in the parameters'
   scope) or an init-capture of a lambda ([expr.prim.lambda.capture]/6,
   which clang also finds in the lambda-declarator [impl.clang]).  Besides
   the parameters analysis has, the name written earlier in the declaration
   analysed, inside parentheses or brackets and followed by what ends a
   declarator (, ) = [ ]), may be one whose scope the analysis of t was not
   given (a function's attribute, a deduction guide's template-arguments).
   Such a name is not known to be undeclared. */
bool semantic_analysis::may_name_unbound_declaration(token_index t,
                                                     uint32_t name) const
{
    for (const parameter_meaning &p : function_parameters)
        if (p.pack_name == name || (p.id && tokens.identifier(p.id) == name))
            return true;
    for (const capture_record &c : lambda_captures) {
        if (!c.init_capture)
            continue;
        uint32_t captured = c.pack_name;
        if (c.variable)
            captured = entity_table[c.variable].name;
        if (captured == name)
            return true;
    }
    if (!current_declaration)
        return false;
    int depth = 0;
    for (token_index k = current_declaration.first_token(); k < t; k++) {
        if (is_operator(tokens[k],
                        preprocessing_op_or_punc::LEFT_PARENTHESIS) ||
            is_operator(tokens[k], preprocessing_op_or_punc::LEFT_BRACKET))
            depth++;
        else if (is_operator(tokens[k],
                             preprocessing_op_or_punc::RIGHT_PARENTHESIS) ||
                 is_operator(tokens[k],
                             preprocessing_op_or_punc::RIGHT_BRACKET))
            depth--;
        if (depth <= 0 || tokens[k].kind != token_kind::identifier ||
            tokens.identifier(k) != name)
            continue;
        const auto &next = tokens[k + 1];
        if (is_operator(next, preprocessing_op_or_punc::COMMA) ||
            is_operator(next, preprocessing_op_or_punc::RIGHT_PARENTHESIS) ||
            is_operator(next, preprocessing_op_or_punc::EQUAL) ||
            is_operator(next, preprocessing_op_or_punc::LEFT_BRACKET) ||
            is_operator(next, preprocessing_op_or_punc::RIGHT_BRACKET))
            return true;
    }
    return false;
}

analysis_result semantic_analysis::id_expression(token_index t,
                                                 expression_meaning &m)
{
    uint32_t name = tokens.identifier(t);
    /* [over.over]: the function target_expression chose for the name */
    if (t && t == overload_target_token)
        return named_entity(t, overload_target_choice, m);
    lookup_result found = lookup_unqualified(name, lookup_filter::any);
    if (found.ambiguous && found.naming_class)
        return ambiguous_member_name(t);
    if (found.ambiguous)
        return ill_formed_at_token(t,
                                   "a name found in two different namespaces "
                                   "whose declarations do not declare the "
                                   "same entity is ill-formed",
                                   "namespace.udir");
    entity_index e = found.entity;
    if (!e && found.unknown_entity) {
        const entity &ue = entity_table[found.unknown_entity];
        if (ue.kind == entity::Kind::none && ue.argument_bound &&
            type_table[ue.type.unqualified()].kind ==
                type::Kind::pointer_to_member) {
            m.type = ue.type;
            m.category = value_category::prvalue;
            if (ue.value)
                m.node = expression_node(semantic_node::Kind::member_pointer, m,
                                         t, static_cast<uint32_t>(ue.value));
            else
                m.node =
                    expression_node(semantic_node::Kind::constant, m, t, 0);
            return analysis_result::well_formed;
        }
        /* [temp.param]/8: a std::nullptr_t parameter's name is a prvalue
           of the null pointer value ([basic.fundamental]) */
        if (ue.kind == entity::Kind::none && ue.argument_bound &&
            fundamental_of(ue.type) == fundamental_type::std_nullptr_t) {
            m.type = qualified_type::make(ue.type.unqualified(), cv_none);
            m.category = value_category::prvalue;
            m.evaluation = constness::constant;
            m.value = 0;
            m.node = expression_node(semantic_node::Kind::constant, m, t, 0);
            return analysis_result::well_formed;
        }
        if (ue.kind == entity::Kind::none && ue.argument_bound &&
            address_parameter_type(ue.type))
            return address_parameter(t, found.unknown_entity, m);
    }
    if (!e && !found.unknown)
        e = library_builtin(name);
    /* [lex.name]/3: a name spelled __builtin_ is the implementation's; a
       scope with names analysis did not follow (found.unknown with no
       entity) does not declare it */
    if (!e && !found.ambiguous && found.unknown && !found.unknown_entity &&
        builtin_spelled(name))
        e = library_builtin(name);
    if (!e)
        e = allocation_builtin(name);
    /* [basic.lookup.unqual]/1: the scopes were searched in order and none
       has the name (no scope had names analysis did not follow); a call's
       argument-dependent lookup ([basic.lookup.argdep]/1) found nothing
       either: the program is ill-formed, as clang says "use of undeclared
       identifier" [impl.clang] */
    bool callee = t && t == overloaded_callee;
    bool adl_applies = callee && callee_has_arguments;
    /* [lex.name]/3: a name of clang's builtins (by its __has_builtin
       answers) is the implementation's, which this front end may not
       have: not known to be undeclared */
    size_t spelled_length = 0;
    const char *spelled =
        tokens.pp.identifier_spelling(name - 1, &spelled_length);
    bool implementation_name =
        !e &&
        (builtin_spelled(name) ||
         clang_has_builtin(tokens.files.behavior, spelled, spelled_length));
    /* [ext:clang_builtin_functions] an x86 builtin elsewhere is undeclared, as clang */
    if (!e && spelled_length > 15 && !memcmp(spelled, "__builtin_ia32_", 15) &&
        !x86_64_target())
        return ill_formed_at_token(t, "use of an undeclared identifier",
                                   "basic.lookup.unqual");
    /* (an arm builtin on x86-64 too) */
    if (!e && spelled_length > 14 && !memcmp(spelled, "__builtin_arm_", 14) &&
        x86_64_target())
        return ill_formed_at_token(t, "use of an undeclared identifier",
                                   "basic.lookup.unqual");
    bool called = callee && !implementation_name;
    /* (a name that is no call's in an instantiation: [temp.res]/10 makes
       the template's definition ill-formed, which clang diagnoses there,
       not in the declaration that instantiates it [impl.clang]; this
       front end does not analyse the definition alone) */
    bool non_call_in_instantiation = !callee && instantiation_depth;
    /* [temp.res]/10: "If a name does not depend on a template-parameter
       ..., a declaration (or set of declarations) for that name shall be
       in scope at the point where the name appears in the template
       definition": only a variable declared after the template has it */
    if (!e && found.unknown && found.declared_late && !callee)
        return ill_formed_at_token(t,
                                   "a name that does not depend on a "
                                   "template-parameter shall be declared "
                                   "before the template definition",
                                   "temp.res");
    if (!e && !found.unknown && !found.ambiguous && !implementation_name &&
        !adl_applies && !declaration_not_parsed_seen &&
        !non_call_in_instantiation && !may_name_unbound_declaration(t, name))
        return ill_formed_at_token(t, "use of an undeclared identifier",
                                   "basic.lookup.unqual");
    if (!e) {
        analysis_result r =
            not_supported(current_declaration,
                          unknown_name_subclause(found, "basic.lookup.unqual"));
        /* a builtin of clang's that this front end has not (its name is
           the implementation's, [lex.name]/3), or the name that has no
           declaration analysis knows: the error names it */
        if (builtin_spelled(name))
            name_unsupported_detail(t, "is a compiler builtin this front end "
                                       "does not have");
        else if (adl_applies && !found.unknown)
            name_unsupported_detail(t, "is called with arguments and has no "
                                       "declaration by unqualified lookup: "
                                       "argument-dependent lookup found "
                                       "none either");
        else if (!called && !found.unknown)
            name_unsupported_detail(t, "is no call's name and has no "
                                       "declaration the analysis knows: no "
                                       "scope has it");
        else
            name_lookup_detail(t, found);
        return r;
    }
    return named_entity(t, e, m);
}

/*
 * [temp.param]/8: "An id-expression naming a non-type template-parameter
 * of class type T denotes a static storage duration object ...; otherwise
 * ... it denotes a prvalue", and of a reference type the object or function
 * referred to ([temp.arg.nontype]/2): an instantiation's name of a pointer
 * parameter is the address of its argument's entity (or the null pointer),
 * of a reference parameter that entity.  Access was checked where the
 * argument was written.
 */
analysis_result semantic_analysis::address_parameter(token_index t,
                                                     entity_index parameter,
                                                     expression_meaning &m)
{
    qualified_type to = entity_table[parameter].type;
    const struct type record = type_table[to.unqualified()];
    bool reference = record.kind == type::Kind::lvalue_reference;
    entity_index e = entity_index_in(entity_table[parameter].value);
    if (!e) {
        m.type = to;
        m.category = value_category::prvalue;
        m.evaluation = constness::constant;
        m.value = 0;
        m.node = expression_node(semantic_node::Kind::constant, m, t, 0);
        return analysis_result::well_formed;
    }
    used(t, e);
    qualified_type object = entity_table[e].type;
    const struct type declared = type_table[object.unqualified()];
    m.type = object;
    if (reference)
        m.type = record.operand;
    m.category = value_category::lvalue;
    m.entity = e;
    m.evaluation = constness::constant;
    m.node = expression_node(semantic_node::Kind::entity, m, t, e.index());
    if (reference) {
        m.entity = 0;
        m.evaluation = constness::unknown;
        return analysis_result::well_formed;
    }
    /* (an array argument's pointer is to its first element, unless the
       parameter points to the array) */
    if (declared.kind == type::Kind::array &&
        !similar(record.operand, object)) {
        VTRY(r, operand_value(current_declaration, m));
    } else {
        address_of_glvalue(t, m);
    }
    /* [temp.arg.nontype]/2: the argument converted to the parameter's type
       ([conv.qual], [conv.fctptr]) */
    if (m.type.unqualified() != to.unqualified()) {
        m.type = qualified_type::make(to.unqualified(), cv_none);
        converted(m, conversion_kind::qualification_cast);
    }
    return analysis_result::well_formed;
}

analysis_result semantic_analysis::named_entity(token_index t, entity_index e,
                                                expression_meaning &m,
                                                bool record_use)
{
    if (entity_table[e].kind == entity::Kind::none)
        return not_supported_because(
            current_declaration,
            unknown_name_subclause(e, "basic.lookup.unqual"),
            "a name of an entity of unknown kind");
    /* [over.over]/1: a name of member function templates and functions,
       used without a call (a call weighs them: member_template_call): the
       function its target selects, template arguments deduced
       ([temp.deduct.funcaddr]), is not analysed */
    if (entity_table[e].details().member_templates)
        return not_supported_because(
            current_declaration, "over.over",
            "a member function template named without a call");
    /* [over.over]: the function target_expression chose for the name */
    bool chosen = t && t == overload_target_token;
    if (chosen)
        e = overload_target_choice;
    /* [over.over]/1 (below): an overload set's name names no one function */
    if ((entity_table[e].kind != entity::Kind::function ||
         !entity_table[e].details().next_overload || t == overloaded_callee ||
         chosen) &&
        record_use)
        used(t, e);
    if (entity_table[e].kind == entity::Kind::enumerator)
        return enumerator_value(t, e, m);
    if (contains_placeholder(entity_table[e].type)) {
        VTRY(r, undeduced_use(t, e));
    }
    if (entity_table[e].kind == entity::Kind::structured_binding)
        return structured_binding_use(t, e, m);
    complete_static_member_array(e);
    const entity &x = entity_table[e];
    if (x.kind != entity::Kind::variable && x.kind != entity::Kind::function)
        return not_supported_because(
            current_declaration, "expr.prim.id",
            "a name that is not a variable or function used as an expression");
    /* [over.over]/1: "An id-expression whose terminal name refers to an
       overload set S and that appears without arguments is resolved to a
       function, a pointer to function, or a pointer to member function for
       a specific function that is chosen from a set of functions selected
       from S determined based on the target type required in the context":
       not analysed; the name of a function called is [over.call.func]'s */
    if (x.kind == entity::Kind::function && x.details().next_overload &&
        t != overloaded_callee && !chosen)
        return not_supported_because(
            current_declaration, "over.over",
            "an overloaded function named without a call or a chosen target");
    /* [dcl.fct.def.delete]/2 (of an overload set or unqualified call subject
       to ADL: the function chosen, resolve_call / call_function) */
    if (x.kind == entity::Kind::function &&
        ((!x.details().next_overload && t != overloaded_callee) || chosen)) {
        VTRY(r, deleted_use(t, e));
    }
    if (x.kind == entity::Kind::variable) {
        VTRY(r, unavailable_use(t, e));
    }
    if (x.nonstatic_member)
        return implicit_member_access(t, e, m);
    /* [class.access]/4: of an overload set called, the function selected
       is checked (call_function) */
    if (x.enclosing &&
        entity_table[x.enclosing].kind == entity::Kind::class_type &&
        !overload_set_called(t, e) && !accessible(e))
        return ill_formed_at_token(t,
                                   "a private or protected member's name can "
                                   "be used only by members and friends of "
                                   "the class in which it is declared",
                                   "class.access");
    if (x.bound_unknown)
        /* (the initializer analysis has no rules for yet) */
        return not_supported_because(
            current_declaration, "dcl.init",
            "a use of an array variable of unknown bound");
    bool deferred_use = false;
    entity_index not_odr_usable_in = {};
    qualified_type captured_view;
    m.category = value_category::lvalue;
    m.type = x.type;
    m.entity = e;
    /* the address of an object or function with static storage duration
       is a constant ([expr.const]/11) */
    m.evaluation = constness::constant;
    /* a variable with automatic storage duration has no constant address;
       reading one usable in constant expressions is still a constant
       ([expr.const]/3) */
    /* [basic.stc.thread]: nor has an object of thread storage duration:
       each thread has its own */
    if (x.automatic || x.c11_thread_local)
        m.evaluation = constness::unknown;
    /* [dcl.fct.default]/7: "A local variable shall not appear as a
       potentially-evaluated expression in a default argument" (a const
       object or a reference may be no odr-use: not decided here) */
    bool evaluated_in_default =
        unevaluated == default_argument_unevaluated && !current_lambda();
    if (init_capture_in_default)
        evaluated_in_default = unevaluated == 0;
    if (x.automatic && default_argument_function &&
        default_argument_unevaluated && evaluated_in_default &&
        e < default_argument_entities_from && !x.type.cv() &&
        type_table[x.type.unqualified()].kind != type::Kind::lvalue_reference &&
        type_table[x.type.unqualified()].kind != type::Kind::rvalue_reference)
        return ill_formed_at_token(t,
                                   "a local variable shall not appear as a "
                                   "potentially-evaluated expression in a "
                                   "default argument",
                                   "dcl.fct.default");
    if (x.automatic && function_state.active) {
        /* [basic.def.odr]/10: a local entity of an enclosing function
           (named in a local class's member function) is not odr-usable
           there: "If a local entity is odr-used in a declarative region in
           which it is not odr-usable, the program is ill-formed".  Whether
           this use is an odr-use (unevaluated, or a constant read) is not
           analysed.  In a lambda's compound-statement it is captured
           (captured_entity) */
        entity_index s = x.enclosing;
        while (s && entity_table[s].kind == entity::Kind::block_scope)
            s = entity_table[s].enclosing;
        if (s && entity_table[s].kind == entity::Kind::function &&
            s != function_state.function) {
            if (!current_lambda()) {
                /* a non-const object of a non-reference type, named in an
                   evaluated operand, is odr-used ([basic.def.odr]/5: no
                   constant read, no unevaluated operand) */
                const type::Kind kind = type_table[x.type.unqualified()].kind;
                if (!unevaluated && !x.type.cv() &&
                    kind != type::Kind::lvalue_reference &&
                    kind != type::Kind::rvalue_reference &&
                    kind != type::Kind::dependent)
                    return ill_formed_at_token(
                        t,
                        "if a local entity is odr-used in a declarative "
                        "region in which it is not odr-usable, the program "
                        "is ill-formed",
                        "basic.def.odr");
                /* [basic.def.odr]/4: a variable usable in constant
                   expressions of a fundamental or enumeration type whose
                   value is read is not odr-used: decided when the body
                   is analysed (resolve_not_odr_usable_uses) */
                const bool known_constant = x.usable == constness::constant &&
                                            (kind == type::Kind::fundamental ||
                                             kind == type::Kind::enumeration);
                if (!unevaluated && !forced_odr_use && known_constant) {
                    deferred_use = true;
                    not_odr_usable_in = function_state.function;
                } else {
                    return not_supported_because(
                        current_declaration, "basic.def.odr",
                        "a use of an enclosing function's local outside a "
                        "lambda");
                }
            } else {
                /* [ext:clang_vla] a variable length array of the enclosing
                   function (captured by reference, or its sizeof): its bound
                   is kept in that function's frame */
                if (has_variable_bound(x.type))
                    return not_supported_because(
                        current_declaration, "expr.prim.lambda.capture",
                        "an enclosing local array of "
                        "variable bound used in a lambda");
                /* [basic.def.odr]/5: a reference usable in constant
                   expressions is not odr-used: the name designates the
                   variable it is bound to (unless the lambda captures it by
                   name) */
                if (x.details().constant_referent && !forced_odr_use &&
                    !captured_by_name(e))
                    return named_entity(t, x.details().constant_referent, m,
                                        record_use);
                bool plain = false;
                VTRY(r, captured_entity(t, e, m, deferred_use, plain));
                if (!plain)
                    return analysis_result::well_formed;
                if (unevaluated && !deferred_use) {
                    /* [expr.prim.lambda.capture]/12: in an unevaluated operand
                       the name has the type of the member that would capture
                       it (decltype((x)) is const float& in a lambda that is
                       not mutable) */
                    qualified_type seen = enclosing_capture_type(
                        e, lambdas.size(), lambda_captures.size());
                    const struct type declared = type_table[seen.unqualified()];
                    if (declared.kind == type::Kind::lvalue_reference ||
                        declared.kind == type::Kind::rvalue_reference)
                        seen = declared.operand;
                    captured_view = seen;
                }
            }
        }
        /* [expr.prim.lambda.capture]/6: an init-capture's name designates
           its member */
        if (x.details().capture_member)
            return closure_member(t, x.details().capture_member, m);
        /* in the lambda-declarator, of the lambda-expression in the body
           of which the name will be a member's: the type as captured */
        if (declaring_lambda && unevaluated && s == function_state.function) {
            lambdas.append(*declaring_lambda);
            qualified_type seen = enclosing_capture_type(
                e, lambdas.size(), lambda_captures.size());
            lambdas.resize(lambdas.size() - 1);
            const struct type declared = type_table[seen.unqualified()];
            if (declared.kind == type::Kind::lvalue_reference ||
                declared.kind == type::Kind::rvalue_reference)
                seen = declared.operand;
            captured_view = seen;
            declared_view_used = true;
        }
    }
    const struct type record = type_table[x.type.unqualified()];
    if (record.kind == type::Kind::lvalue_reference ||
        record.kind == type::Kind::rvalue_reference) {
        /* [expr.type]/1: "If an expression initially has the type
           "reference to T", the type is adjusted to T prior to any further
           analysis." */
        m.type = record.operand;
        m.entity = 0;
        /* [expr.const]/5.12: a reference is usable only with "a preceding
           initialization": not modelled */
        m.evaluation = constness::unknown;
    }
    if (captured_view.unqualified())
        m.type = captured_view;
    m.node = expression_node(semantic_node::Kind::entity, m, t, e.index());
    if (deferred_use) {
        pending_use u;
        u.node = m.node;
        u.variable = e;
        u.at = t;
        u.lambda_depth = lambdas.size();
        u.this_entity = function_state.this_entity;
        u.not_odr_usable_in = not_odr_usable_in;
        pending_uses.append(u);
    }
    return analysis_result::well_formed;
}

/*
 * [expr.prim.id.qual]/1:
 *
 *     qualified-id:
 *         nested-name-specifier template_opt unqualified-id
 *
 * /2: "A nested-name-specifier that denotes a class, optionally followed by
 * the keyword template, and then followed by the name of a member of
 * either that class or one of its base classes, is a qualified-id ... The
 * result is the member.  The type of the result is the type of the member.
 * The result is an lvalue if the member is a static member function or a
 * data member and a prvalue otherwise."  /3: "A nested-name-specifier that
 * denotes a namespace ... followed by the name of a member of that
 * namespace (or the name of a member of a namespace made visible by a
 * using-directive), is a qualified-id ... The result is the member. ... The
 * result is an lvalue if the member is a function, a variable, or a
 * structured binding ([dcl.struct.bind]) and a prvalue otherwise."  /4: "A
 * nested-name-specifier that denotes an enumeration ([dcl.enum]), followed
 * by the name of an enumerator of that enumeration, is a qualified-id that
 * refers to the enumerator."
 *
 * The name after the nested-name-specifier is looked up in the scope it
 * nominates ([basic.lookup.qual]); in a member function a non-static
 * member so named is a class member access as an unqualified name is
 * ([class.mfct.non-static]/2).
 */
analysis_result semantic_analysis::qualified_id(QualifiedId n,
                                                expression_meaning &m)
{
    if (n.size() >= 2 && n[0].is(syntax_kind::nested_name_specifier) &&
        n[n.size() - 1].is(syntax_kind::simple_template_id) &&
        (n.size() == 2 ||
         (n.size() == 3 && n[1].is(standard_keyword::template_))))
        return qualified_template_id(n, m);
    if (n.size() != 2 || !n.nested_name_specifier())
        return not_supported_because(n, "expr.prim.id.qual",
                                     "a qualified-id of an unhandled form");
    VTRY_VALUE(scope, nested_name_specifier(n.nested_name_specifier()));
    token_index t = 0;
    uint32_t name = 0;
    if (n.identifier()) {
        t = n.identifier().token();
        name = tokens.identifier(t);
    } else if (auto function = n[1].operator_function_id()) {
        declarator_meaning function_name;
        VTRY(or_, operator_function_id(function, function_name));
        t = function_name.id;
        name = tokens.identifier(t);
    } else if (auto conversion = n[1].conversion_function_id()) {
        return qualified_conversion_function(n, conversion, scope.entity, m);
    } else {
        return ill_formed(n,
                          "a qualified-id ending in neither an "
                          "identifier nor an operator name",
                          "expr.prim.id.qual");
    }
    entity_index c = scope.entity;
    if (auto enumeration = as_enumeration(c)) {
        /* an unscoped enumeration's enumerators are bound in it as well as
           in its enclosing scope (enum_specifier) */
        entity_index e = entity_table.find(c, name);
        if (!e || entity_table[e].kind != entity::Kind::enumerator) {
            /* (incomplete without a fixed underlying type: in its own
               enumerator-list, where the enumerators declared so far are
               all bound, [basic.scope.pdecl]/7) */
            if (!enumeration->complete() && !enumeration->known_incomplete())
                return not_supported_because(
                    n, "dcl.enum",
                    "an enumerator not found in an enum without a fixed "
                    "underlying type");
            return ill_formed_at_token(t,
                                       "a nested-name-specifier that denotes "
                                       "an enumeration shall be followed by "
                                       "the name of an enumerator of that "
                                       "enumeration",
                                       "expr.prim.id.qual");
        }
        used(t, e);
        m = expression_meaning();
        return enumerator_value(t, e, m);
    }
    if (t && t == overload_target_token) {
        if (is_namespace(c))
            return named_entity(t, overload_target_choice, m);
        return class_member_value(n, t, overload_target_choice, m);
    }
    if (!is_namespace(c) &&
        name == operator_name(preprocessing_op_or_punc::EQUAL)) {
        VTRY(declared, named_assignment_operators(c, n));
    }
    lookup_result found = lookup_qualified(c, name, lookup_filter::any);
    Access introduced = Access::public_;
    if (!is_namespace(c) && entity_table[c].kind == entity::Kind::class_type &&
        entity_table.bound_by_using_access(c, name, introduced)) {
        using_named x;
        x.at = t;
        x.naming = c;
        using_named_members.append(x);
    }
    if (found.ambiguous && found.naming_class)
        return ambiguous_member_name(t);
    if (found.ambiguous)
        /* [namespace.qual]/3: "if the use of m is not one that allows a
           unique declaration to be chosen from S(X, m), the program is
           ill-formed" */
        return ill_formed_at_token(t,
                                   "the use of a name is ill-formed if it "
                                   "does not allow a unique declaration to "
                                   "be chosen from those found in the "
                                   "namespaces",
                                   "namespace.qual");
    /* [over.over]/1: the name of a class's member function templates or
       overloaded functions, with no call: an overload set kept as its
       name's token, whose target type chooses (a specialization's
       S<int>::f, which no plain-name qualifier chain finds) */
    /* (not the operand of &, a pointer to member's: [expr.unary.op]/4) */
    token_index first = first_token(n);
    bool address_of =
        first.index() &&
        tokens[first - 1].kind == token_kind::operator_or_punctuator &&
        preprocessing_op_or_punc_primary(tokens[first - 1].op_or_punc) ==
            preprocessing_op_or_punc::AMPERSAND;
    if (found.unknown && !found.entity && t && t != overloaded_callee &&
        !is_namespace(c) && !address_of) {
        function_set set;
        if (scoped_function_set(c, t, set)) {
            OverloadQualifier q;
            q.at = t;
            q.scope = c;
            overload_qualifiers.append(q);
            m = expression_meaning();
            m.overload_name = t;
            return analysis_result::well_formed;
        }
    }
    if (found.unknown)
        return not_supported_because(
            n, "over", "a qualified name whose lookup has an unknown result");
    entity_index e = found.entity;
    if (is_namespace(c)) {
        /* [namespace.qual]/3: "if S(X, m) is the empty set, the program is
           ill-formed"; a name not found may be one a declaration analysis
           has no rules for declares */
        if (!e && !c && builtin_spelled(name))
            /* [lex.name]/3: a name spelled __builtin_ is the
               implementation's, declared at global namespace scope as
               [impl.clang] clang does, so ::__builtin_copysignl names it */
            e = library_builtin(name);
        if (!e)
            return not_supported_because(
                n, "basic.lookup.qual",
                "a name not found in the nominated namespace");
        m = expression_meaning();
        return named_entity(t, e, m);
    }
    if (!e && name == operator_name(preprocessing_op_or_punc::EQUAL))
        /* [class.copy.assign]/2: the implicitly-declared assignment
           operators are declared only when not trivial */
        return not_supported_because(
            n, "class.copy.assign",
            "naming an assignment operator that has not been declared");
    if (!e)
        /* [class.qual]/1: the name after it is looked up in the class
           ([class.member.lookup]): finding nothing, clang's "no member
           named" */
        return ill_formed_at_token(t,
                                   "a qualified name shall name a member of "
                                   "the class its nested-name-specifier "
                                   "nominates",
                                   "basic.lookup.qual");
    if (entity_table[e].kind != entity::Kind::function ||
        !entity_table[e].details().next_overload || t == overloaded_callee)
        used(t, e);
    if (entity_table[e].kind == entity::Kind::enumerator) {
        /* [namespace.udecl]/19: one a using-enum-declaration introduced
           has its access in the naming class */
        entity_index through = 0;
        if (entity_table.bound_by_using(c, name))
            through = c;
        if (!accessible(e, through))
            return ill_formed_at_token(t,
                                       "a private or protected member's name "
                                       "can be used only by members and "
                                       "friends of the class in which it is "
                                       "declared",
                                       "class.access");
        m = expression_meaning();
        return enumerator_value(t, e, m);
    }
    const entity &x = entity_table[e];
    if (x.details().member_templates)
        /* [over.over]/1 (named_entity) */
        return not_supported_because(
            n, "over.over",
            "a qualified name of a member function template without a call");
    /* [over.over]/1, [dcl.fct.def.delete]/2 (named_entity) */
    if (x.kind == entity::Kind::function && x.details().next_overload &&
        t != overloaded_callee)
        return not_supported_because(
            n, "over.over",
            "a qualified overloaded function name without a call");
    return class_member_value(n, t, e, m);
}

/*
 * [expr.prim.id.qual]/2 with [temp.names]/1: C::f<A> or C::template f<A>,
 * a template-id naming the one member function template of the class's
 * name, every template argument explicit and none dependent
 * ([temp.arg.explicit]/4): the specialization is the member named, used
 * as C::f is (&C::f<A>: a pointer to member, [expr.unary.op]/4, of a
 * non-static one).  Several templates of the name, or arguments left to
 * deduce from a target type ([temp.deduct.funcaddr]), are [over.over]'s.
 */
analysis_result semantic_analysis::qualified_template_id(SyntaxRef n,
                                                         expression_meaning &m)
{
    SyntaxElement id = n[n.size() - 1];
    if (id.size() < 3 || !id[0].is_identifier())
        return not_supported_because(
            n, "temp.names",
            "a qualified template-id without an identifier and arguments");
    VTRY_VALUE(scope, nested_name_specifier(n[0]));
    token_index t = id[0].token();
    if (is_namespace(scope.entity)) {
        lookup_result x = lookup_qualified(scope.entity, tokens.identifier(t),
                                           lookup_filter::any);
        if (x.ambiguous)
            return ill_formed_at_token(t,
                                       "the use of a name is ill-formed if it "
                                       "does not allow a unique declaration to "
                                       "be chosen from those found in the "
                                       "namespaces",
                                       "namespace.qual");
        entity_index named = x.entity;
        if (!named)
            named = x.unknown_entity;
        if (template_ref ct = concept_of(named))
            return concept_id(id, ct, m);
        if (template_ref vt = variable_template_of(named))
            return variable_template_id_of(id, vt, m);
        /* [namespace.qual] N::f<A>: a function template's specialization,
           as f<A> (function_template_id_value) */
        if (template_ref ft = function_template_of(x.unknown_entity))
            return function_template_id_value(n, ft, m);
        return not_supported_because(
            n, "expr.prim.id.qual",
            "a template-id in a scope where no template is found for it");
    }
    if (entity_table[scope.entity].kind != entity::Kind::class_type)
        return not_supported_because(
            n, "expr.prim.id.qual",
            "a qualified template-id in a scope that is not a class");
    lookup_result x = lookup_qualified(scope.entity, tokens.identifier(t),
                                       lookup_filter::any);
    entity_index held = 0;
    if (x.unknown && !x.entity && !x.ambiguous) {
        if (template_ref vt = variable_template_of(x.unknown_entity))
            return variable_template_id_of(id.index(), vt, m);
        if (member_function_template_of(x.unknown_entity))
            held = x.unknown_entity;
    } else if (x.entity && !x.ambiguous &&
               entity_table[x.entity].details().member_templates)
        held = member_templates_of(x.entity);
    owned_array<template_ref> group;
    if (held)
        function_template_overloads(held, group);
    /* ([namespace.memdef]/3: a friend declaration is not found by an
       unqualified lookup) */
    owned_array<template_ref> found_templates;
    for (template_ref t2 : group)
        if (!function_templates[t2].friend_declaration)
            found_templates.append(t2);
    group = static_cast<owned_array<template_ref> &&>(found_templates);
    /* [temp.deduct]/8: a class with no member of the name (T::template
       f<T> in a requires-expression) */
    if (group.empty() && !x.ambiguous && !x.unknown && !x.entity &&
        !x.unknown_entity)
        return ill_formed(n,
                          "a qualified name shall name a member of the class "
                          "its nested-name-specifier nominates",
                          "class.qual");
    entity_index e = 0;
    VTRY(specialized, member_template_specialization(n, id, t, group, e));
    return class_member_value(n, t, e, m);
}

/*
 * [temp.arg.explicit]/4 with [over.over]/2: the one specialization the
 * template-id id (at the name's token t) names among the member function
 * templates group, every template argument explicit and none dependent,
 * in e; n is the expression it is part of (C::f<A>, a.f<A>).
 */
analysis_result semantic_analysis::member_template_specialization(
    SyntaxRef n, SyntaxElement id, token_index t,
    owned_array<template_ref> &group, entity_index &e)
{
    analysis_result r = analysis_result::well_formed;
    /* [temp.arg.explicit]/3, [over.over]/2: of several templates, those
       the written arguments do not fit (a non-type argument of another
       type: V8Console::call<&V8Console::memoryGetterCallback>, overloaded
       by the member pointer's signature) are no candidates; when the
       arguments give every parameter of the one left, it is named */
    if (group.size() > 1) {
        owned_array<SyntaxElement> text;
        owned_array<bool> text_expansion;
        VTRY(tr, written_arguments_of(id, text, text_expansion));
        owned_array<template_ref> fitting;
        for (template_ref g : group) {
            if (function_templates[g].parameter_count != text.size())
                continue;
            size_t uses = name_uses.size();
            uint32_t independent = independent_errors;
            uint32_t dependent = dependent_errors;
            size_t unsupported_before = unsupported.size();
            substitution_mark mark = mark_substitution();
            owned_array<template_argument> values;
            analysis_result w = analysis_result::well_formed;
            {
                diagnostics_suppressed hush(diagnostics);
                w = explicit_function_arguments(id, g, text, text_expansion,
                                                values);
            }
            name_uses.resize(uses);
            independent_errors = independent;
            dependent_errors = dependent;
            unsupported.resize(unsupported_before);
            (void)undo_substitution(mark);
            if (w == analysis_result::well_formed &&
                values.size() == function_templates[g].parameter_count)
                fitting.append(g);
        }
        if (fitting.size() == 1) {
            group.clear();
            group.append(fitting[0]);
        }
    }
    if (group.size() != 1)
        return not_supported_because(
            n, "over.over",
            "a member template-id naming no template or several");
    template_ref ft = group[0];
    owned_array<SyntaxElement> written;
    owned_array<bool> expansion;
    VTRY_SET(r, written_arguments_of(id, written, expansion));
    const function_template &of = function_templates[ft];
    uint32_t parameters = of.parameter_count;
    bool trailing_pack = parameters && template_parameter_is_pack(
                                           of.first_parameter + parameters - 1);
    owned_array<template_argument> specified;
    for (size_t i = 0; i < written.size(); i++) {
        /* [temp.variadic]/5: a pack expansion's pattern, once per element */
        uint32_t times = 1;
        if (expansion[i]) {
            /* (a substitution failure of the specialization named is not
               all found yet: refused where one decides) */
            if (substituting)
                return not_supported_because(
                    n, "temp.variadic",
                    "a pack expansion in explicit template arguments of a "
                    "member in a substitution");
            token_index first = first_token(written[i]);
            token_index end = first + 1;
            if (!written[i].is_token())
                end = written[i].end_token();
            if (end > first + 1 && SyntaxElement::from_token(end - 1).is(
                                       preprocessing_op_or_punc::ELLIPSIS))
                end--;
            if (!expansion_count(first, end, times))
                return not_supported_because(
                    n, "temp.variadic",
                    "an explicit argument pack expansion of undetermined "
                    "length");
        }
        for (uint32_t k = 0; k < times; k++) {
            uint32_t position = explicit_argument_position(
                ft, static_cast<uint32_t>(specified.size()));
            if (position == UINT32_MAX)
                return not_supported_because(
                    n, "temp.arg.explicit",
                    "an explicit template argument with no matching parameter");
            template_argument a;
            {
                expansion_scope each(*this, expansion[i], k, true);
                VTRY_SET(r, template_argument_for(id.index(), ft, position,
                                                  written[i], specified.data(),
                                                  a));
            }
            if (depends_on_template_parameter(a.type) || a.template_entity ||
                a.kind == template_argument::kind_t::pack)
                return not_supported_because(
                    n, "temp.dep",
                    "a dependent, template or pack explicit template argument");
            specified.append(a);
        }
    }
    uint32_t fixed = parameters - trailing_pack;
    if (specified.size() < fixed ||
        (!trailing_pack && specified.size() != fixed))
        return not_supported_because(
            n, "over.over", "a template-id not giving every template argument");
    if (trailing_pack) {
        template_argument rest =
            make_pack({specified.data() + fixed,
                       static_cast<uint32_t>(specified.size()) - fixed});
        specified.resize(fixed);
        specified.append(rest);
    }
    VTRY_SET(r, instantiate(n, function_templates[ft].entity, specified.data(),
                            static_cast<uint32_t>(specified.size()), e));
    used(t, e);
    return analysis_result::well_formed;
}

entity_index semantic_analysis::using_naming_class(token_index t) const
{
    for (size_t i = using_named_members.size(); i-- > 0;)
        if (using_named_members[i].at == t)
            return using_named_members[i].naming;
    return 0;
}

/* [class.access.base]/5: the naming class of the qualified-id n, the class
   its nested-name-specifier nominates (0: none, or a dependent one) */
entity_index semantic_analysis::qualified_naming_class(SyntaxRef n)
{
    entity_index naming = {};
    if (!n.is(syntax_kind::qualified_id) || !n.size() ||
        !n[0].is(syntax_kind::nested_name_specifier))
        return naming;
    size_t uses_before = name_uses.size();
    nominated_scope q;
    if (nested_name_specifier(n[0], false).into(q) ==
            analysis_result::well_formed &&
        !q.dependent && q.entity &&
        entity_table[q.entity].kind == entity::Kind::class_type)
        naming = q.entity;
    name_uses.resize(uses_before);
    return naming;
}

/* the member e of a class a qualified-id names (at its token t): a pointer
   to member's operand, (*this)'s member, or the static member itself */
analysis_result semantic_analysis::class_member_value(SyntaxRef n,
                                                      token_index t,
                                                      entity_index e,
                                                      expression_meaning &m)
{
    complete_static_member_array(e);
    const entity &x = entity_table[e];
    if (x.kind == entity::Kind::function && !x.details().next_overload) {
        VTRY(r, deleted_use(t, e));
    }
    if (contains_placeholder(x.type)) {
        VTRY(r, undeduced_use(t, e));
    }
    if (x.nonstatic_member && n == member_pointer_operand)
        return member_pointer_constant(t, e, m, qualified_naming_class(n));
    if (x.nonstatic_member)
        return implicit_member_access(t, e, m, qualified_naming_class(n));
    /* [impl.clang]: -fms-compatibility takes a dependent type name without
       typename */
    if (instantiation_depth && !tokens.files.behavior.microsoft_compatibility &&
        (x.kind == entity::Kind::class_type ||
         x.kind == entity::Kind::enumeration ||
         x.kind == entity::Kind::typedef_name))
        return ill_formed_at_token(t,
                                   "a qualified-id naming a type is not an "
                                   "id-expression (a dependent type name "
                                   "needs typename)",
                                   "temp.res");
    if (x.kind != entity::Kind::function && x.kind != entity::Kind::variable)
        return not_supported_because(
            n, "expr.prim.id.qual",
            "a qualified-id naming neither a function nor a variable");
    /* [class.access]/4, as named_entity */
    if (!overload_set_called(t, e) && !accessible(e, using_naming_class(t)))
        return ill_formed_at_token(t,
                                   "a private or protected member's name can "
                                   "be used only by members and friends of "
                                   "the class in which it is declared",
                                   "class.access");
    /* [class.access.base]/5.3: a protected member named in class N is
       accessible "in a member or friend of class N, or in a member of a
       class P derived from N": not in a friend of P, unless P is the class
       the nested-name-specifier names (/5.4) */
    entity_index naming = {};
    if (x.access == Access::protected_ && !using_naming_class(t) &&
        !overload_set_called(t, e) && x.enclosing &&
        entity_table[x.enclosing].kind == entity::Kind::class_type)
        naming = qualified_naming_class(n);
    if (naming && !accessible_named_in(naming, x.enclosing, x.access))
        return ill_formed_at_token(t,
                                   "a protected member named in a class is "
                                   "accessible only in a member or friend of "
                                   "that class or in a member of a class "
                                   "derived from it",
                                   "class.access.base");
    /* [basic.def.odr]/5: a reference usable in constant expressions is not
       odr-used: the name designates the entity it is bound to */
    if (x.details().constant_referent && !forced_odr_use)
        return named_entity(t, x.details().constant_referent, m);
    /* [expr.prim.id.qual]/2: "The result is the member ... The result is
       an lvalue if the member is a static member function or a data
       member" */
    m = expression_meaning();
    m.category = value_category::lvalue;
    m.type = x.type;
    m.entity = e;
    m.evaluation = constness::constant;
    const struct type record = type_table[x.type.unqualified()];
    if (record.kind == type::Kind::lvalue_reference ||
        record.kind == type::Kind::rvalue_reference) {
        /* [expr.type]/1: "If an expression initially has the type
           "reference to T", the type is adjusted to T prior to any further
           analysis." */
        m.type = record.operand;
        m.entity = 0;
        m.evaluation = constness::unknown;
    }
    m.node = expression_node(semantic_node::Kind::entity, m, t, e.index());
    return analysis_result::well_formed;
}

} // namespace cplusplus

namespace cplusplus
{

/*
 * [class.conv.fct]/1, [class.qual]/1: C::operator T names the conversion
 * function to T of the class C (or one of its bases), found by lookup in C;
 * a member named so is a qualified member (Base::operator bool() in a
 * derived class's member function: [class.mfct.non-static]/2, no virtual
 * call, [class.virtual]/16).
 */
analysis_result semantic_analysis::qualified_conversion_function(
    QualifiedId n, SyntaxElement conversion, entity_index c,
    expression_meaning &m)
{
    if (is_namespace(c) || entity_table[c].kind != entity::Kind::class_type)
        return ill_formed(n,
                          "a conversion-function-id shall name a member of "
                          "a class",
                          "class.conv.fct");
    qualified_type target;
    VTRY(r, conversion_type(conversion.index(), target));
    require_complete(c);
    owned_array<entity_index> functions, templates;
    if (!visible_conversion_functions(c, functions, templates) ||
        templates.size())
        return not_supported_because(n, "class.conv.fct",
                                     "a qualified conversion function name "
                                     "in a class with conversion templates");
    entity_index found;
    for (entity_index f : functions) {
        if (type_table[entity_table[f].type.unqualified()].operand != target)
            continue;
        if (found)
            return not_supported_because(n, "class.conv.fct",
                                         "a qualified conversion function "
                                         "name with several functions");
        found = f;
    }
    if (!found)
        return ill_formed(n,
                          "a qualified name shall name a member of the "
                          "class its nested-name-specifier nominates",
                          "basic.lookup.qual");
    return class_member_value(n, conversion.first_token(), found, m);
}

} // namespace cplusplus
