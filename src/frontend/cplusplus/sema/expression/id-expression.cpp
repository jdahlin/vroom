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

namespace
{
/* [ext:microsoft_seh] the builtins clang's Builtins.td declares for an
   __except (ExceptionCode, ExceptionInfo) */
bool spelled_as(const char *spelled, size_t length, const char *name)
{
    return strlen(name) == length && !memcmp(name, spelled, length);
}

bool seh_builtin_spelled(const char *spelled, size_t length)
{
    return spelled_as(spelled, length, "__exception_code") ||
           spelled_as(spelled, length, "_exception_code") ||
           spelled_as(spelled, length, "__exception_info") ||
           spelled_as(spelled, length, "_exception_info");
}
} // namespace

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
bool SemanticAnalysis::may_name_unbound_declaration(TokenIndex t,
                                                    uint32_t name) const
{
    for (const ParameterMeaning &p : function_parameters)
        if (p.pack_name == name || (p.id && tokens.identifier(p.id) == name))
            return true;
    for (const CaptureRecord &c : lambda_captures) {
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
    for (TokenIndex k = current_declaration.first_token(); k < t; k++) {
        if (is_operator(tokens[k], PreprocessingOpOrPunc::LeftParenthesis) ||
            is_operator(tokens[k], PreprocessingOpOrPunc::LeftBracket))
            depth++;
        else if (is_operator(tokens[k],
                             PreprocessingOpOrPunc::RightParenthesis) ||
                 is_operator(tokens[k], PreprocessingOpOrPunc::RightBracket))
            depth--;
        if (depth <= 0 || tokens[k].kind != TokenKind::Identifier ||
            tokens.identifier(k) != name)
            continue;
        const auto &next = tokens[k + 1];
        if (is_operator(next, PreprocessingOpOrPunc::Comma) ||
            is_operator(next, PreprocessingOpOrPunc::RightParenthesis) ||
            is_operator(next, PreprocessingOpOrPunc::Equal) ||
            is_operator(next, PreprocessingOpOrPunc::LeftBracket) ||
            is_operator(next, PreprocessingOpOrPunc::RightBracket))
            return true;
    }
    return false;
}

AnalysisResult SemanticAnalysis::id_expression(TokenIndex t,
                                               ExpressionMeaning &m)
{
    uint32_t name = tokens.identifier(t);
    /* [over.over]: the function target_expression chose for the name */
    if (t && t == overload_target_token)
        return named_entity(t, declared_of(overload_target_choice), m);
    LookupResult found = lookup_unqualified(name, LookupFilter::Any);
    if (found.ambiguous && found.naming_class)
        return ambiguous_member_name(t);
    if (found.ambiguous)
        return ill_formed_at_token(t,
                                   "a name found in two different namespaces "
                                   "whose declarations do not declare the "
                                   "same entity is ill-formed",
                                   "namespace.udir");
    Optional<sema::Declared> e = found.entity;
    if (!e && found.unknown_entity) {
        const Entity &ue = entity_table[found.unknown_entity];
        if (ue.kind == Entity::Kind::None && ue.argument_bound &&
            type_table[ue.type.unqualified()].kind ==
                Type::Kind::PointerToMember) {
            m.type = ue.type;
            m.category = ValueCategory::Prvalue;
            if (ue.value)
                m.node = expression_node(SemanticNode::Kind::MemberPointer, m,
                                         t, static_cast<uint32_t>(ue.value));
            else
                m.node = expression_node(SemanticNode::Kind::Constant, m, t, 0);
            return AnalysisResult::WellFormed;
        }
        /* [temp.param]/8: a std::nullptr_t parameter's name is a prvalue
           of the null pointer value ([basic.fundamental]) */
        if (ue.kind == Entity::Kind::None && ue.argument_bound &&
            fundamental_of(ue.type) == FundamentalType::StdNullptrT) {
            m.type = QualifiedType::make(ue.type.unqualified(), cv_none);
            m.category = ValueCategory::Prvalue;
            m.evaluation = Constness::Constant;
            m.value = 0;
            m.node = expression_node(SemanticNode::Kind::Constant, m, t, 0);
            return AnalysisResult::WellFormed;
        }
        if (ue.kind == Entity::Kind::None && ue.argument_bound &&
            address_parameter_type(ue.type))
            return address_parameter(t, found.unknown_entity.value(), m);
    }
    /* [temp.names]/1, [temp.variable]: a variable template's name is no
       expression without its template arguments (clang's "use of variable
       template ... requires template arguments") */
    if (!e && found.unknown_entity && !found.ambiguous &&
        entity_table[found.unknown_entity].kind == Entity::Kind::None &&
        names_variable_template(found.unknown_entity) &&
        !(tokens[t + 1].kind == TokenKind::OperatorOrPunctuator &&
          preprocessing_op_or_punc_primary(tokens[t + 1].op_or_punc) ==
              PreprocessingOpOrPunc::Less))
        return ill_formed_at_token(t,
                                   "a variable template is named with its "
                                   "template arguments",
                                   "temp.names");
    /* [over.over]/1: a function template's name without template
       arguments, no call's and with no target type that chose one of its
       specializations (overload_target_token, above): clang's "address of
       overloaded function cannot be cast", "reference to overloaded
       function could not be resolved" */
    if (!e && found.unknown_entity && !found.ambiguous &&
        entity_table[found.unknown_entity].kind == Entity::Kind::None &&
        names_function_template(found.unknown_entity) &&
        t != overloaded_callee && !instantiation_depth &&
        /* ((f)(17): a parenthesized callee) */
        !(t &&
          is_operator(tokens[t - 1], PreprocessingOpOrPunc::LeftParenthesis) &&
          is_operator(tokens[t + 1],
                      PreprocessingOpOrPunc::RightParenthesis)) &&
        !(tokens[t + 1].kind == TokenKind::OperatorOrPunctuator &&
          preprocessing_op_or_punc_primary(tokens[t + 1].op_or_punc) ==
              PreprocessingOpOrPunc::Less))
        return ill_formed_at_token(t,
                                   "a function template's name with no "
                                   "target type chooses no specialization",
                                   "over.over");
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
        tokens.files.identifiers.spelling(name - 1, &spelled_length);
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
    /* [ext:microsoft_seh] (-fms-extensions) _exception_code() and
       _exception_info() are builtins of an __except's filter or block,
       which none encloses here; named alone, a builtin that is not called
       ([impl.clang] "builtin functions must be directly called") */
    if (!e && !found.unknown && tokens.files.behavior.microsoft_extensions &&
        seh_builtin_spelled(spelled, spelled_length)) {
        if (callee)
            return ill_formed_at_token(t,
                                       "a structured exception handling "
                                       "builtin is only allowed in an "
                                       "__except block or filter expression",
                                       "ext.microsoft");
        return ill_formed_at_token(
            t, "builtin functions must be directly called", "ext.microsoft");
    }
    /* (a declaration not parsed may have the name where this lookup
       sees it; a call's argument-dependent lookup may look anywhere) */
    bool unparsed_has = unparsed_may_declare_visible(name, {});
    if (adl_applies)
        unparsed_has = unparsed_may_declare(name);
    if (!e && !found.unknown && !found.ambiguous && !implementation_name &&
        (!adl_applies || !instantiation_depth) && !unparsed_has &&
        !non_call_in_instantiation && !may_name_unbound_declaration(t, name))
        return ill_formed_at_token(t, "use of an undeclared identifier",
                                   "basic.lookup.unqual");
    /* [expr.prim.id]/2 with [class.mfct.non-static]/2: the name of a
       class's non-static member function templates alone, not called, is
       this->name, which [expr.ref]/6.3.2 allows only before a call */
    if (!e && !callee && found.unknown && found.unknown_entity &&
        nonstatic_member_templates_alone(found.unknown_entity))
        return ill_formed_at_token(t,
                                   "a non-static member function named by a "
                                   "class member access can be used only as "
                                   "the left-hand operand of a member "
                                   "function call",
                                   "expr.ref");
    /* [ext:microsoft_declspec] a property of the class named alone in a
       member function: this->p ([impl.clang] its accessors' calls on
       *this, property_use) */
    if (!e && found.unknown && found.unknown_entity && has_this_object()) {
        bool property = false;
        for (const MsPropertyAccessors &a : ms_properties)
            property = property || a.property == index_of(found.unknown_entity);
        if (property) {
            VTRY(r, this_object(t, m));
            return property_use(SyntaxElement::from_token(t),
                                found.unknown_entity.value(), m);
        }
    }
    /* [basic.lookup.unqual], [expr.prim.id.unqual]/1: a __builtin_ name
       that clang does not have either ([impl.clang]: by its __has_builtin
       answers) and that no declaration declares is an undeclared name; a
       system header's (the target builtins of clang's own intrinsic
       headers, which the answers do not list) are left as they were */
    if (!e && !found.unknown && builtin_spelled(name) && !in_system_header(t)) {
        size_t builtin_length = 0;
        const char *builtin_name =
            tokens.files.identifiers.spelling(name - 1, &builtin_length);
        if (!clang_has_builtin(tokens.files.behavior, builtin_name,
                               builtin_length) &&
            !unparsed_has)
            return ill_formed_at_token(t, "an undeclared name",
                                       "basic.lookup.unqual");
    }
    if (!e) {
        AnalysisResult r =
            not_supported(current_declaration,
                          unknown_name_subclause(found, "basic.lookup.unqual"));
        /* a builtin of clang's that this front end has not (its name is
           the implementation's, [lex.name]/3), or the name that has no
           declaration analysis knows: the error names it */
        if (builtin_spelled(name))
            name_unsupported_detail(t, "is a compiler builtin this front end "
                                       "does not have");
        else if (adl_applies && !found.unknown) {
            name_unsupported_detail(t, "is called with arguments and has no "
                                       "declaration by unqualified lookup: "
                                       "argument-dependent lookup found "
                                       "none either");
            /* (a declaration not parsed may declare it, unparsed_has) */
            if (unparsed_has)
                last_unsupported_held_by_unparsed(name);
        } else if (!called && !found.unknown) {
            name_unsupported_detail(t, "is no call's name and has no "
                                       "declaration the analysis knows: no "
                                       "scope has it");
            /* (only declarations in error may declare it: a follow-on) */
            if (unparsed_declarers_in_error(name))
                unsupported[unsupported.size() - 1].follows_error = true;
        } else
            name_lookup_detail(t, found);
        return r;
    }
    Optional<sema::Class> naming = {};
    if (found.naming_class)
        naming = found.naming_class->as_class();
    return named_entity(t, e.value(), m, true,
                        {.bound_in = found.bound_in,
                         .naming = naming,
                         .reachable_in = found.reachable_in,
                         .found_in = found.found_in});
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
AnalysisResult SemanticAnalysis::address_parameter(TokenIndex t,
                                                   sema::Declared parameter,
                                                   ExpressionMeaning &m)
{
    QualifiedType to = entity_table[parameter].type;
    const struct Type record = type_table[to.unqualified()];
    bool reference = record.kind == Type::Kind::LvalueReference;
    const Optional<sema::Declared> target =
        declared_in_field(entity_table[parameter].value);
    if (!target) {
        m.type = to;
        m.category = ValueCategory::Prvalue;
        m.evaluation = Constness::Constant;
        m.value = 0;
        m.node = expression_node(SemanticNode::Kind::Constant, m, t, 0);
        return AnalysisResult::WellFormed;
    }
    const sema::Declared e = target.value();
    used(t, e);
    QualifiedType object = entity_table[e].type;
    const struct Type declared = type_table[object.unqualified()];
    m.type = object;
    if (reference)
        m.type = record.operand;
    m.category = ValueCategory::Lvalue;
    m.entity = e;
    m.evaluation = Constness::Constant;
    m.node = expression_node(SemanticNode::Kind::Entity, m, t, e.index());
    if (reference) {
        m.entity = {};
        m.evaluation = Constness::Unknown;
        return AnalysisResult::WellFormed;
    }
    /* (an array argument's pointer is to its first element, unless the
       parameter points to the array) */
    if (declared.kind == Type::Kind::Array &&
        !similar(record.operand, object)) {
        VTRY(r, operand_value(current_declaration, m));
    } else {
        address_of_glvalue(t, m);
    }
    /* [temp.arg.nontype]/2: the argument converted to the parameter's type
       ([conv.qual], [conv.fctptr]) */
    if (m.type.unqualified() != to.unqualified()) {
        m.type = QualifiedType::make(to.unqualified(), cv_none);
        converted(m, ConversionKind::QualificationCast);
    }
    return AnalysisResult::WellFormed;
}

/* t names the overload set of e unqualified, inside a non-static member
   function, and every function of the set is a non-static member */
bool SemanticAnalysis::nonstatic_overload_set_alone(TokenIndex t,
                                                    sema::Function e)
{
    if (!has_this_object() || t == TokenIndex{})
        return false;
    const Token &before = tokens[t - 1];
    if (before.kind == TokenKind::OperatorOrPunctuator) {
        PreprocessingOpOrPunc p =
            preprocessing_op_or_punc_primary(before.op_or_punc);
        if (p == PreprocessingOpOrPunc::ColonColon ||
            p == PreprocessingOpOrPunc::Dot ||
            p == PreprocessingOpOrPunc::Arrow ||
            p == PreprocessingOpOrPunc::Ampersand)
            return false;
    }
    OwnedArray<sema::Function> set;
    overload_set(e, set);
    for (sema::Function f : set)
        if (entity_table[f].kind != Entity::Kind::Function ||
            !entity_table[f].nonstatic_member)
            return false;
    return !set.empty();
}

/* whether the name at t is all of a decltype((x)): [impl.clang] the one
   operand in a lambda's noexcept-specifier that has the type of the capture;
   any other names the variable outside */
bool SemanticAnalysis::parenthesized_decltype_operand(TokenIndex t) const
{
    uint32_t depth = 0;
    while (is_operator(tokens[t - depth - 1],
                       PreprocessingOpOrPunc::LeftParenthesis) &&
           is_operator(tokens[t + depth + 1],
                       PreprocessingOpOrPunc::RightParenthesis))
        depth++;
    return depth > 1 && syntax_parser.keyword_of(tokens[t - depth - 1]) ==
                            StandardKeyword::Decltype;
}

AnalysisResult SemanticAnalysis::named_entity(TokenIndex t,
                                              sema::Declared e_declared,
                                              ExpressionMeaning &m,
                                              bool record_use, FoundAs found_as)
{
    sema::Declared e = e_declared;
    if (entity_table[e].kind == Entity::Kind::None)
        return not_supported_because(
            current_declaration,
            unknown_name_subclause(declared_or_none(e), "basic.lookup.unqual"),
            "a name of an entity of unknown kind");
    /* [ext:gnu_attributes] a weakref declaration names the target's symbol,
       weakly: not made by code generation yet */
    if (entity_table[e].gnu_flags.has(GnuFlag::WeakRef))
        return not_supported_because(current_declaration, "ext.gnu",
                                     "a use of a weakref declaration");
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
        e = declared_of(overload_target_choice);
    /* [over.over]/1 (below): an overload set's name names no one function */
    if ((entity_table[e].kind != Entity::Kind::Function ||
         !entity_table[e].details().next_overload || t == overloaded_callee ||
         chosen) &&
        record_use)
        used(t, e);
    if (entity_table[e].kind == Entity::Kind::Enumerator)
        return enumerator_value(t, enumerator_of(e), m, found_as);
    if (contains_placeholder(entity_table[e].type)) {
        VTRY(r, undeduced_use(t, function_or_variable_of(e)));
    }
    if (entity_table[e].kind == Entity::Kind::StructuredBinding)
        return structured_binding_use(t, declared_of(e), m);
    complete_static_member_array(declared_of(e));
    VTRY(defined, define_named_static_member(declared_of(e)));
    const Entity &x = entity_table[e];
    /* [expr.prim.id.unqual]/1: a namespace is no expression */
    if (is_namespace(declared_or_none(e)))
        return ill_formed_at_token(t,
                                   "a namespace name is used as an expression",
                                   "expr.prim.id.unqual");
    /* [expr.prim.id]/1: a type's name is no expression */
    if (x.kind == Entity::Kind::TypedefName)
        return ill_formed_at_token(t, "a type name is used as an expression",
                                   "expr.prim.id");
    if (x.kind != Entity::Kind::Variable && x.kind != Entity::Kind::Function)
        return not_supported_because(
            current_declaration, "expr.prim.id",
            "a name that is not a variable or function used as an expression");
    /* [over.over]/1: "An id-expression whose terminal name refers to an
       overload set S and that appears without arguments is resolved to a
       function, a pointer to function, or a pointer to member function for
       a specific function that is chosen from a set of functions selected
       from S determined based on the target type required in the context":
       not analysed; the name of a function called is [over.call.func]'s */
    if (x.kind == Entity::Kind::Function && x.details().next_overload &&
        t != overloaded_callee && !chosen && t &&
        nonstatic_overload_set_alone(t, function_of(e)))
        /* [expr.prim.id]/2 with [class.mfct.non-static]/2: an unqualified
           name of member functions all non-static is this->name, which
           [expr.ref]/6.3.2 allows only before a call */
        return ill_formed_at_token(t,
                                   "a non-static member function named by "
                                   "a class member access can be used only "
                                   "as the left-hand operand of a member "
                                   "function call",
                                   "expr.ref");
    /* (a function is no operand of . : no target chooses one) */
    if (x.kind == Entity::Kind::Function && x.details().next_overload &&
        t != overloaded_callee && !chosen && t &&
        is_operator(tokens[t + 1], PreprocessingOpOrPunc::Dot))
        return ill_formed_at_token(t,
                                   "a reference to an overloaded function "
                                   "has no members",
                                   "over.over");
    /* [over.over]/1: an unevaluated operand (decltype, sizeof) has no target
       to choose the function: clang's "reference to overloaded function
       could not be resolved" */
    if (x.kind == Entity::Kind::Function && x.details().next_overload &&
        t != overloaded_callee && !chosen && unevaluated)
        return ill_formed_at_token(t,
                                   "a reference to an overloaded function in "
                                   "an unevaluated operand has no target",
                                   "over.over");
    if (x.kind == Entity::Kind::Function && x.details().next_overload &&
        t != overloaded_callee && !chosen)
        return not_supported_because(
            current_declaration, "over.over",
            "an overloaded function named without a call or a chosen target");
    /* [dcl.fct.def.delete]/2 (of an overload set or unqualified call subject
       to ADL: the function chosen, resolve_call / call_function) */
    if (x.kind == Entity::Kind::Function &&
        ((!x.details().next_overload && t != overloaded_callee) || chosen)) {
        VTRY(r, deleted_use(t, function_of(e)));
    }
    if (x.kind == Entity::Kind::Variable) {
        VTRY(r, unavailable_use(t, declared_of(e)));
    }
    if (x.kind == Entity::Kind::Function && t && t != overloaded_callee &&
        noescape_parameters && x.first_declaration) {
        const SyntaxRef d = entity_table.declaration(x.first_declaration).node;
        if (names_noescape(d.first_token(), d.end_token()))
            return not_supported_because(
                current_declaration, "dcl.fct",
                "the type of a function with a noescape parameter");
    }
    /* [ext:gnu_attributes] clang: the address of a function with a
       non-tautological enable_if condition cannot be taken */
    if (x.kind == Entity::Kind::Function &&
        x.gnu_flags.has(GnuFlag::EnableIf) && !x.nonstatic_member &&
        t != overloaded_callee && !unevaluated) {
        for (const DiagnoseIfCondition &d : enable_ifs_by_call)
            if (d.function == e && d.condition)
                return ill_formed_at_token(
                    t,
                    "the address of a function with a non-tautological "
                    "enable_if condition cannot be taken",
                    "ext.clang");
    }
    if (x.nonstatic_member && default_argument_function &&
        evaluated_in_default())
        return ill_formed_at_token(
            t,
            "a non-static member shall not appear in a default argument "
            "unless it is the id-expression of a class member access or "
            "forms a pointer to member",
            "dcl.fct.default");
    if (x.nonstatic_member)
        return implicit_member_access(t, field_or_function_of(e), m);
    /* [class.access]/4: of an overload set called, the function selected
       is checked (call_function) */
    if (!overload_set_called(t, declared_of(e))) {
        VTRY(allowed, member_access_allowed(t, declared_of(e)));
    }
    if (x.bound_unknown)
        /* (the initializer analysis has no rules for yet) */
        return not_supported_because(
            current_declaration, "dcl.init",
            "a use of an array variable of unknown bound");
    bool deferred_use = false;
    Optional<sema::Function> not_odr_usable_in;
    QualifiedType captured_view;
    m.category = ValueCategory::Lvalue;
    m.type = x.type;
    /* [dcl.array]/8: the type an unqualified name has in this block */
    if (x.kind == Entity::Kind::Variable && !block_types.empty() && t &&
        !is_operator(tokens[t - 1], PreprocessingOpOrPunc::ColonColon))
        m.type = block_type_of(variable_of(e));
    m.entity = declared_or_none(e);
    /* the address of an object or function with static storage duration
       is a constant ([expr.const]/11) */
    m.evaluation = Constness::Constant;
    /* a variable with automatic storage duration has no constant address;
       reading one usable in constant expressions is still a constant
       ([expr.const]/3) */
    /* [basic.stc.thread]: nor has an object of thread storage duration:
       each thread has its own */
    if (x.automatic || x.c11_thread_local)
        m.evaluation = Constness::Unknown;
    /* [dcl.fct.default]/7: "A local variable shall not appear as a
       potentially-evaluated expression in a default argument" (a const
       object or a reference may be no odr-use: not decided here) */
    if (default_argument_param_scope &&
        x.enclosing == default_argument_param_scope && evaluated_in_default())
        return ill_formed_at_token(t,
                                   "a parameter shall not appear as a "
                                   "potentially-evaluated expression in a "
                                   "default argument",
                                   "dcl.fct.default");
    if (x.automatic && default_argument_function &&
        default_argument_unevaluated && evaluated_in_default() &&
        e.index().index() < default_argument_entities_from.first &&
        !x.type.cv() &&
        type_table[x.type.unqualified()].kind != Type::Kind::LvalueReference &&
        type_table[x.type.unqualified()].kind != Type::Kind::RvalueReference)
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
        sema::Scope s = scope_at(x.enclosing);
        while (!s.is_global() &&
               entity_table[s].kind == Entity::Kind::BlockScope)
            s = entity_table[s].enclosing;
        if (!s.is_global() && entity_table[s].kind == Entity::Kind::Function &&
            s != index_of(function_state.function)) {
            if (!current_lambda()) {
                /* a non-const object of a non-reference type, named in an
                   evaluated operand, is odr-used ([basic.def.odr]/5: no
                   constant read, no unevaluated operand) */
                const Type::Kind kind = type_table[x.type.unqualified()].kind;
                /* (a reference too before C++11, where reading one is no
                   constant expression) */
                const bool reference = kind == Type::Kind::LvalueReference ||
                                       kind == Type::Kind::RvalueReference;
                if (!unevaluated && !x.type.cv() &&
                    kind != Type::Kind::Dependent &&
                    (!reference || !tokens.files.behavior.has(
                                       LanguageFeature::RvalueReferences)))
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
                const bool known_constant = x.usable == Constness::Constant &&
                                            (kind == Type::Kind::Fundamental ||
                                             kind == Type::Kind::Enumeration);
                if (unevaluated) {
                    /* [basic.def.odr]/3: an unevaluated operand does not
                       odr-use the enclosing function's local variable */
                } else if (!forced_odr_use && known_constant) {
                    deferred_use = true;
                    not_odr_usable_in = function_state.function;
                } else if (x.usable == Constness::NotConstant && !reference &&
                           !forced_odr_use) {
                    /* (a reference to an object of static storage is usable
                       in constant expressions, so naming it is no odr-use:
                       which one this is is not known) */
                    return ill_formed_at_token(
                        t,
                        "a local variable of the enclosing function is "
                        "odr-used where it is not odr-usable",
                        "basic.def.odr");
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
                    !captured_by_name(variable_or_binding_of(e)))
                    return named_entity(
                        t, declared_of(x.details().constant_referent), m,
                        record_use);
                bool plain = false;
                VTRY(r, captured_entity(t, variable_or_binding_of(e), m,
                                        deferred_use, plain));
                if (!plain)
                    return AnalysisResult::WellFormed;
                if (unevaluated && !deferred_use) {
                    /* [expr.prim.lambda.capture]/12: in an unevaluated operand
                       the name has the type of the member that would capture
                       it (decltype((x)) is const float& in a lambda that is
                       not mutable) */
                    QualifiedType seen = enclosing_capture_type(
                        declared_of(e), lambdas.size(), lambda_captures.size());
                    const struct Type declared = type_table[seen.unqualified()];
                    if (declared.kind == Type::Kind::LvalueReference ||
                        declared.kind == Type::Kind::RvalueReference)
                        seen = declared.operand;
                    captured_view = seen;
                }
            }
        }
        /* [expr.prim.lambda.capture]/6: an init-capture's name designates
           its member */
        if (x.details().capture_member)
            return closure_member(t, field_of(x.details().capture_member), m);
        /* in the lambda-declarator, of the lambda-expression in the body
           of which the name will be a member's: the type as captured */
        if (declaring_lambda && unevaluated &&
            s == index_of(function_state.function) &&
            (!declarator_lambda || parenthesized_decltype_operand(t))) {
            lambdas.append(*declaring_lambda);
            QualifiedType seen = enclosing_capture_type(
                declared_of(e), lambdas.size(), lambda_captures.size());
            lambdas.resize(lambdas.size() - 1);
            const struct Type declared = type_table[seen.unqualified()];
            if (declared.kind == Type::Kind::LvalueReference ||
                declared.kind == Type::Kind::RvalueReference)
                seen = declared.operand;
            captured_view = seen;
            declared_view_used = true;
        }
    }
    const struct Type record = type_table[x.type.unqualified()];
    if (record.kind == Type::Kind::LvalueReference ||
        record.kind == Type::Kind::RvalueReference) {
        /* [expr.type]/1: "If an expression initially has the type
           "reference to T", the type is adjusted to T prior to any further
           analysis." */
        m.type = record.operand;
        m.entity = {};
        /* [expr.const]/5.12: a reference is usable only with "a preceding
           initialization": not modelled */
        m.evaluation = Constness::Unknown;
    }
    if (captured_view.unqualified())
        m.type = captured_view;
    m.node = expression_node(SemanticNode::Kind::Entity, m, t, e.index());
    if (deferred_use) {
        PendingUse u;
        u.node = m.node;
        u.variable = e;
        u.at = t;
        u.lambda_depth = lambdas.size();
        u.this_entity = function_state.this_entity;
        u.not_odr_usable_in = not_odr_usable_in;
        pending_uses.append(u);
    }
    return AnalysisResult::WellFormed;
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
AnalysisResult SemanticAnalysis::qualified_id(QualifiedId n,
                                              ExpressionMeaning &m)
{
    if (n.size() >= 2 &&
        first_element(n.elements()).is(SyntaxKind::NestedNameSpecifier) &&
        (last_element(n.elements()).is(SyntaxKind::SimpleTemplateId) ||
         (last_element(n.elements()).is(SyntaxKind::TemplateId) &&
          last_element(n.elements()).size() >= 3 &&
          first_element(last_element(n.elements()).elements())
              .operator_function_id())) &&
        (n.size() == 2 ||
         (n.size() == 3 &&
          first_element(n.elements(1)).is(StandardKeyword::Template))))
        return qualified_template_id(n, m);
    /* [temp.names]/5: a template argument list follows the name a
       template keyword prefixes in an expression */
    if (n.size() == 3 && n.nested_name_specifier() &&
        first_element(n.elements(1)).is(StandardKeyword::Template) &&
        last_element(n.elements()).is_identifier())
        return ill_formed(n,
                          "a template argument list is expected after a name "
                          "prefixed by the template keyword",
                          "temp.names");
    if (n.size() != 2 || !n.nested_name_specifier())
        return not_supported_because(n, "expr.prim.id.qual",
                                     "a qualified-id of an unhandled form");
    VTRY_VALUE(scope, nested_name_specifier(n.nested_name_specifier()));
    TokenIndex t = 0;
    uint32_t name = 0;
    if (n.identifier()) {
        t = n.identifier().token();
        name = tokens.identifier(t);
    } else if (auto function =
                   first_element(n.elements(1)).operator_function_id()) {
        DeclaratorMeaning function_name;
        VTRY(or_, operator_function_id(function, function_name));
        t = function_name.id;
        name = tokens.identifier(t);
    } else if (auto conversion =
                   first_element(n.elements(1)).conversion_function_id()) {
        if (!is_class_entity(scope.entity))
            return ill_formed(n,
                              "a conversion-function-id shall name a member "
                              "of a class",
                              "class.conv.fct");
        return qualified_conversion_function(n, conversion,
                                             scope.entity.to_class(), m);
    } else {
        return ill_formed(n,
                          "a qualified-id ending in neither an "
                          "identifier nor an operator name",
                          "expr.prim.id.qual");
    }
    const sema::Scope c = scope.entity;
    if (auto enumeration = as_enumeration(c)) {
        /* an unscoped enumeration's enumerators are bound in it as well as
           in its enclosing scope (enum_specifier) */
        const Optional<sema::Declared> e = find_declared(c, name);
        if (!e || entity_table[e.value()].kind != Entity::Kind::Enumerator) {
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
        m = ExpressionMeaning();
        return enumerator_value(t, enumerator_of(e.value()), m, {});
    }
    if (t && t == overload_target_token) {
        if (is_namespace(declared_or_none(c)))
            return named_entity(t, declared_of(overload_target_choice), m);
        return class_member_value(n, t, declared_of(overload_target_choice),
                                  c.to_class(), m);
    }
    if (!is_namespace(declared_or_none(c)) &&
        name == operator_name(PreprocessingOpOrPunc::Equal)) {
        VTRY(declared, named_assignment_operators(c.to_class(), n));
    }
    LookupResult found = lookup_qualified(scope_at(c), name, LookupFilter::Any);
    if (!is_namespace(declared_or_none(c)) &&
        entity_table[c].kind == Entity::Kind::ClassType) {
        /* (0: another instantiation named one through its class here) */
        Optional<sema::Scope> naming = {};
        if (entity_table.bound_by_using(c, name))
            naming = c;
        if (naming || using_naming_class(t))
            using_named_members.append({.at = t, .naming = index_of(naming)});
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
    TokenIndex first = first_token(n);
    bool address_of =
        first.index() &&
        tokens[first - 1].kind == TokenKind::OperatorOrPunctuator &&
        preprocessing_op_or_punc_primary(tokens[first - 1].op_or_punc) ==
            PreprocessingOpOrPunc::Ampersand;
    if (found.unknown && !found.entity && t && t != overloaded_callee &&
        !is_namespace(declared_or_none(c)) && !address_of) {
        FunctionSet set;
        if (scoped_function_set(declared_or_none(c), t, set)) {
            OverloadQualifier q;
            q.at = t;
            q.scope = c;
            overload_qualifiers.append(q);
            m = ExpressionMeaning();
            m.overload_name = t;
            return AnalysisResult::WellFormed;
        }
    }
    if (found.unknown && is_namespace(declared_or_none(c)) && t &&
        t == overloaded_callee &&
        !strcmp(found.unknown_because, "namespace.udir")) {
        /* [namespace.qual]/2, [namespace.udir]/6: the called name's
           functions in several namespaces the using-directives nominate
           are one overload set: the call's candidates (call_function) */
        OwnedArray<sema::Declared> declared;
        LookupResult again = with_value(collected_names, declared, [&] {
            return lookup_qualified(scope_at(c), name, LookupFilter::Any);
        });
        if (functions_of_several_namespaces(again, declared)) {
            for (size_t i = 1; i < declared.size(); i++)
                qualified_callee_functions.append(function_of(declared[i]));
            m = ExpressionMeaning();
            return named_entity(t, declared_of(declared[0]), m);
        }
    }
    /* [ext:microsoft_declspec] &C::p of a property ([impl.clang]
       "address of property expression requested") */
    if (found.unknown && found.unknown_entity && n.first_token().index() > 0 &&
        is_operator(tokens[n.first_token() - 1],
                    PreprocessingOpOrPunc::Ampersand))
        for (const MsPropertyAccessors &a : ms_properties)
            if (a.property == index_of(found.unknown_entity))
                return ill_formed(n, "the address of a property is requested",
                                  "ext.gnu");
    /* ... else C::p in a member function of C or a class derived from it:
       this->C::p ([impl.clang], property_use) */
    if (found.unknown && found.unknown_entity && has_this_object())
        for (const MsPropertyAccessors &a : ms_properties)
            if (a.property == index_of(found.unknown_entity)) {
                VTRY(r, this_object(n.first_token(), m));
                return property_use(n, found.unknown_entity.value(), m);
            }
    /* [temp.names]/1, [temp.variable]: a variable template's name is no
       expression without its template arguments (in a requirement or a
       constraint a substitution failure: libstdc++'s
       _S_has_simple_extra_args || _S_has_simple_extra_args<_Args...>) */
    if (found.unknown && found.unknown_entity && !found.ambiguous &&
        entity_table[found.unknown_entity].kind == Entity::Kind::None &&
        names_variable_template(found.unknown_entity))
        return ill_formed(n,
                          "a variable template is named with its template "
                          "arguments",
                          "temp.names");
    if (found.unknown)
        return not_supported_because(
            n, "over", "a qualified name whose lookup has an unknown result");
    Optional<sema::Declared> e = found.entity;
    if (is_namespace(declared_or_none(c))) {
        /* [namespace.qual]/3: "if S(X, m) is the empty set, the program is
           ill-formed"; a name not found may be one a declaration analysis
           has no rules for declares */
        if (!e && c.is_global() && builtin_spelled(name))
            /* [lex.name]/3: a name spelled __builtin_ is the
               implementation's, declared at global namespace scope as
               [impl.clang] clang does, so ::__builtin_copysignl names it */
            e = library_builtin(name);
        if (!e)
            return not_supported_because(
                n, "basic.lookup.qual",
                "a name not found in the nominated namespace");
        m = ExpressionMeaning();
        return named_entity(t, e.value(), m, true,
                            {.found_in = found.found_in});
    }
    if (!e && name == operator_name(PreprocessingOpOrPunc::Equal))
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
    const sema::Declared named = e.value();
    if (named.entity().kind != Entity::Kind::Function ||
        !named.entity().details().next_overload || t == overloaded_callee)
        used(t, named);
    if (named.entity().kind == Entity::Kind::Enumerator) {
        /* [namespace.udecl]/19: one a using-enum-declaration introduced
           has its access in the naming class */
        m = ExpressionMeaning();
        return enumerator_value(t, enumerator_of(named), m,
                                {.bound_in = found.bound_in,
                                 .naming = c.as_class(),
                                 .reachable_in = found.reachable_in,
                                 .found_in = found.found_in});
    }
    const Entity &x = named.entity();
    if (x.details().member_templates)
        /* [over.over]/1 (named_entity) */
        return not_supported_because(
            n, "over.over",
            "a qualified name of a member function template without a call");
    /* [over.over]/1, [dcl.fct.def.delete]/2 (named_entity) */
    if (x.kind == Entity::Kind::Function && x.details().next_overload &&
        t != overloaded_callee)
        return not_supported_because(
            n, "over.over",
            "a qualified overloaded function name without a call");
    return class_member_value(n, t, named, c.to_class(), m);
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
AnalysisResult SemanticAnalysis::qualified_template_id(SyntaxRef n,
                                                       ExpressionMeaning &m)
{
    SyntaxElement id = last_element(n.elements());
    SyntaxElement written = first_element(id.elements());
    if (id.size() < 3 ||
        (!written.is_identifier() && !written.operator_function_id()))
        return not_supported_because(
            n, "temp.names",
            "a qualified template-id without an identifier and arguments");
    VTRY_VALUE(scope, nested_name_specifier(first_element(n.elements())));
    TokenIndex t = 0;
    if (auto function = written.operator_function_id()) {
        DeclaratorMeaning function_name;
        VTRY(named_operator, operator_function_id(function, function_name));
        t = function_name.id;
    } else {
        t = written.token();
    }
    if (is_namespace(declared_or_none(scope.entity))) {
        LookupResult x = lookup_qualified(scope.entity, tokens.identifier(t),
                                          LookupFilter::Any);
        if (x.ambiguous)
            return ill_formed_at_token(t,
                                       "the use of a name is ill-formed if it "
                                       "does not allow a unique declaration to "
                                       "be chosen from those found in the "
                                       "namespaces",
                                       "namespace.qual");
        Optional<sema::Declared> named = x.entity;
        if (!named)
            named = x.unknown_entity;
        if (TemplateRef ct = concept_of(named))
            return concept_id(id, ct, m);
        if (TemplateRef vt = variable_template_of(named))
            return variable_template_id_of(id, vt, m);
        /* [namespace.qual] N::f<A>: a function template's specialization,
           as f<A> (function_template_id_value) */
        if (TemplateRef ft = function_template_of(x.unknown_entity))
            return function_template_id_value(n, ft, m);
        return not_supported_because(
            n, "expr.prim.id.qual",
            "a template-id in a scope where no template is found for it");
    }
    if (entity_table[scope.entity].kind != Entity::Kind::ClassType)
        return not_supported_because(
            n, "expr.prim.id.qual",
            "a qualified template-id in a scope that is not a class");
    LookupResult x =
        lookup_qualified(scope.entity, tokens.identifier(t), LookupFilter::Any);
    Optional<sema::Declared> held = {};
    if (x.unknown && !x.entity && !x.ambiguous) {
        if (TemplateRef vt = variable_template_of(x.unknown_entity))
            return variable_template_id_of(id, vt, m);
        if (member_function_template_of(x.unknown_entity))
            held = x.unknown_entity;
    } else if (x.entity && !x.ambiguous &&
               entity_table[x.entity].details().member_templates)
        held = member_templates_of(x.entity);
    OwnedArray<TemplateRef> group;
    if (held)
        function_template_overloads(held, group);
    /* ([namespace.memdef]/3: a friend declaration is not found by an
       unqualified lookup) */
    OwnedArray<TemplateRef> found_templates;
    for (TemplateRef t2 : group)
        if (!function_templates[t2].friend_declaration)
            found_templates.append(t2);
    group = static_cast<OwnedArray<TemplateRef> &&>(found_templates);
    /* [temp.deduct]/8: a class with no member of the name (T::template
       f<T> in a requires-expression) */
    if (group.empty() && !x.ambiguous && !x.unknown && !x.entity &&
        !x.unknown_entity)
        return ill_formed(n,
                          "a qualified name shall name a member of the class "
                          "its nested-name-specifier nominates",
                          "class.qual");
    Optional<sema::Declared> e;
    VTRY(specialized, member_template_specialization(n, id, t, group, e));
    return class_member_value(n, t, e.value(), scope.entity.to_class(), m);
}

/*
 * [temp.arg.explicit]/4 with [over.over]/2: the one specialization the
 * template-id id (at the name's token t) names among the member function
 * templates group, every template argument explicit and none dependent,
 * in e; n is the expression it is part of (C::f<A>, a.f<A>).
 */
AnalysisResult SemanticAnalysis::member_template_specialization(
    SyntaxRef n, SyntaxElement id, TokenIndex t, OwnedArray<TemplateRef> &group,
    Optional<sema::Declared> &e, bool class_member_access)
{
    AnalysisResult r = AnalysisResult::WellFormed;
    /* [temp.arg.explicit]/3, [over.over]/2: of several templates, those
       the written arguments do not fit (a non-type argument of another
       type: V8Console::call<&V8Console::memoryGetterCallback>, overloaded
       by the member pointer's signature) are no candidates; when the
       arguments give every parameter of the one left, it is named */
    if (group.size() > 1) {
        OwnedArray<SyntaxElement> text;
        OwnedArray<bool> text_expansion;
        VTRY(tr, written_arguments_of(id, text, text_expansion));
        OwnedArray<TemplateRef> fitting;
        for (TemplateRef g : group) {
            if (function_templates[g].parameter_count != text.size())
                continue;
            size_t uses = name_uses.size();
            uint32_t independent = independent_errors;
            uint32_t dependent = dependent_errors;
            size_t unsupported_before = unsupported.size();
            SubstitutionMark mark = mark_substitution();
            OwnedArray<TemplateArgument> values;
            AnalysisResult w = AnalysisResult::WellFormed;
            {
                DiagnosticsSuppressed hush(diagnostics);
                w = explicit_function_arguments(id, g, text, text_expansion,
                                                values);
            }
            name_uses.resize(uses);
            independent_errors = independent;
            dependent_errors = dependent;
            unsupported.resize(unsupported_before);
            (void)undo_substitution(mark);
            if (w == AnalysisResult::WellFormed &&
                values.size() == function_templates[g].parameter_count)
                fitting.append(g);
        }
        if (fitting.size() == 1) {
            group.clear();
            group.append(fitting[0]);
        }
    }
    /* [impl.clang] a class member access naming several templates (or
       none the arguments fit) without a call is resolved by no target:
       clang's "cannot create a non-constant pointer to member function",
       even where [over.over]/1 has a target */
    if (group.size() != 1 && class_member_access)
        return ill_formed(n,
                          "an overloaded member function named by a class "
                          "member access without a call",
                          "over.over");
    if (group.size() != 1)
        return not_supported_because(
            n, "over.over",
            "a member template-id naming no template or several");
    TemplateRef ft = group[0];
    OwnedArray<SyntaxElement> written;
    OwnedArray<bool> expansion;
    VTRY_SET(r, written_arguments_of(id, written, expansion));
    const FunctionTemplate &of = function_templates[ft];
    uint32_t parameters = of.parameter_count;
    bool trailing_pack = parameters && template_parameter_is_pack(
                                           of.first_parameter + parameters - 1);
    OwnedArray<TemplateArgument> specified;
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
            TokenIndex first = first_token(written[i]);
            TokenIndex end = first + 1;
            if (!written[i].is_token())
                end = written[i].end_token();
            if (end > first + 1 && SyntaxElement::from_token(end - 1).is(
                                       PreprocessingOpOrPunc::Ellipsis))
                end--;
            if (!expansion_count(first, end, times))
                return not_supported_because(
                    n, "temp.variadic",
                    "an explicit argument pack expansion of undetermined "
                    "length");
        }
        for (uint32_t k = 0; k < times; k++) {
            uint32_t position =
                explicit_argument_position(ft, specified.size());
            if (position == UINT32_MAX)
                return not_supported_because(
                    n, "temp.arg.explicit",
                    "an explicit template argument with no matching parameter");
            TemplateArgument a;
            {
                /* by parameter, as the argument's type sees them */
                OwnedArray<TemplateArgument> before;
                for (const TemplateArgument &one : specified)
                    before.append(one);
                group_expanded_packs(ft, before);
                ExpansionScope each(*this, expansion[i], k, true);
                VTRY_SET(r, template_argument_for(id, ft, position, written[i],
                                                  before.data(), a));
            }
            if (depends_on_template_parameter(a.type) || a.template_entity ||
                a.kind == TemplateArgument::KindT::Pack)
                return not_supported_because(
                    n, "temp.dep",
                    "a dependent, template or pack explicit template argument");
            specified.append(a);
        }
    }
    /* [temp.arg.explicit]/9: a pack expanded from an enclosing one is
       one argument, a pack of its elements */
    uint32_t expanded_size = 0;
    if (trailing_pack)
        trailing_pack = !expanded_pack_size(ft, parameters - 1, expanded_size);
    if (!specified.empty())
        group_expanded_packs(ft, specified);
    uint32_t fixed = parameters - trailing_pack;
    if (specified.size() < fixed ||
        (!trailing_pack && specified.size() != fixed))
        return not_supported_because(
            n, "over.over", "a template-id not giving every template argument");
    if (trailing_pack) {
        TemplateArgument rest =
            make_pack({specified.data() + fixed, specified.size() - fixed});
        specified.resize(fixed);
        specified.append(rest);
    }
    VTRY_SET(r, instantiate(n, template_name_of(function_templates[ft].entity),
                            specified.data(), specified.size(), e));
    used(t, index_of(e));
    return AnalysisResult::WellFormed;
}

void SemanticAnalysis::note_object_access(TokenIndex t, sema::Class object,
                                          sema::Class base)
{
    EntityIndex refused = 0;
    if (!accessible_named_in(object, base, Access::Public, 0))
        refused = base.index();
    if (refused || inaccessible_object(t))
        inaccessible_objects.append({.at = t, .naming = refused});
}

bool SemanticAnalysis::inaccessible_object(TokenIndex t) const
{
    for (size_t i = inaccessible_objects.size(); i-- > 0;)
        if (inaccessible_objects[i].at == t)
            return !!inaccessible_objects[i].naming;
    return false;
}

Optional<sema::Class> SemanticAnalysis::using_naming_class(TokenIndex t) const
{
    for (size_t i = using_named_members.size(); i-- > 0;)
        if (using_named_members[i].at == t)
            return class_or_none(using_named_members[i].naming);
    return {};
}

/* the member e of the class naming a qualified-id names (at its token t): a pointer
   to member's operand, (*this)'s member, or the static member itself */
/* [dcl.fct.default]: whether a use here is potentially evaluated in a
   default argument (in an init-capture, from no unevaluated operand) */
bool SemanticAnalysis::evaluated_in_default()
{
    if (init_capture_in_default)
        return unevaluated == 0;
    return unevaluated == default_argument_unevaluated &&
           (!current_lambda() || lambdas.size() == default_argument_lambdas);
}

AnalysisResult SemanticAnalysis::class_member_value(SyntaxRef n, TokenIndex t,
                                                    sema::Declared e,
                                                    sema::Class naming,
                                                    ExpressionMeaning &m)
{
    complete_static_member_array(e);
    VTRY(defined, define_named_static_member(e));
    const Entity &x = entity_table[e];
    if (x.kind == Entity::Kind::Function && !x.details().next_overload) {
        VTRY(r, deleted_use(t, function_of(e)));
    }
    if (contains_placeholder(x.type)) {
        VTRY(r, undeduced_use(t, function_or_variable_of(e)));
    }
    if (x.nonstatic_member && n == member_pointer_operand)
        return member_pointer_constant(t, field_or_function_of(e), m, naming);
    if (x.nonstatic_member && default_argument_function &&
        evaluated_in_default())
        return ill_formed_at_token(
            t,
            "a non-static member shall not appear in a default argument "
            "unless it is the id-expression of a class member access or "
            "forms a pointer to member",
            "dcl.fct.default");
    if (x.nonstatic_member)
        return implicit_member_access(t, field_or_function_of(e), m, naming);
    /* [impl.clang]: -fms-compatibility takes a dependent type name without
       typename where a type-id may stand (sizeof's parenthesized operand,
       with clang's -Wtypename-missing), not as an expression's operand */
    bool type_id_operand = false;
    if (tokens.files.behavior.microsoft_compatibility &&
        n.first_token().index() >= 2) {
        TokenIndex before = n.first_token() - 1;
        const Token &keyword = tokens[before - 1];
        type_id_operand =
            is_operator(tokens[before],
                        PreprocessingOpOrPunc::LeftParenthesis) &&
            is_operator(tokens[n.end_token()],
                        PreprocessingOpOrPunc::RightParenthesis) &&
            keyword.kind == TokenKind::Keyword &&
            (syntax_parser.keyword_of(keyword) == StandardKeyword::Sizeof ||
             syntax_parser.keyword_of(keyword) == StandardKeyword::Alignof);
    }
    if (instantiation_depth && !type_id_operand &&
        (x.kind == Entity::Kind::ClassType ||
         x.kind == Entity::Kind::Enumeration ||
         x.kind == Entity::Kind::TypedefName))
        return ill_formed_at_token(t,
                                   "a qualified-id naming a type is not an "
                                   "id-expression (a dependent type name "
                                   "needs typename)",
                                   "temp.res");
    if (x.kind != Entity::Kind::Function && x.kind != Entity::Kind::Variable)
        return not_supported_because(
            n, "expr.prim.id.qual",
            "a qualified-id naming neither a function nor a variable");
    /* a set whose first function is static: the call may choose another */
    if (x.kind == Entity::Kind::Function && has_this_object()) {
        const Optional<sema::Class> object = current_class();
        bool ambiguous = false;
        if (object && *object != naming && base_step(object, naming, ambiguous))
            note_object_access(t, *object, naming);
    }
    /* [class.access]/4, as named_entity */
    if (!overload_set_called(t, e)) {
        VTRY(allowed, member_access_allowed(
                          t, e, (scope_of(using_naming_class(t))).as_class()));
    }
    /* [class.access.base]/5.3: a protected member named in class N is
       accessible "in a member or friend of class N, or in a member of a
       class P derived from N": not in a friend of P, unless P is the class
       the nested-name-specifier names (/5.4) */
    if (overload_set_called(t, e) || using_naming_class(t)) {
        /* (call_function's, and the using-declaration's access above) */
    } else if (x.access == Access::Public) {
        VTRY(inherited, member_access_allowed(t, e, naming));
    } else if (x.access == Access::Protected && !x.enclosing.is_global() &&
               entity_table[x.enclosing].kind == Entity::Kind::ClassType &&
               !accessible_named_in(naming, x.enclosing.to_class(), x.access)) {
        VTRY(denied, access_error(t,
                                  "a protected member named in a class is "
                                  "accessible only in a member or friend of "
                                  "that class or in a member of a class "
                                  "derived from it",
                                  "class.access.base"));
    }
    /* [basic.def.odr]/5: a reference usable in constant expressions is not
       odr-used: the name designates the entity it is bound to */
    if (x.details().constant_referent && !forced_odr_use)
        return named_entity(t, declared_of(x.details().constant_referent), m);
    /* [expr.prim.id.qual]/2: "The result is the member ... The result is
       an lvalue if the member is a static member function or a data
       member" */
    m = ExpressionMeaning();
    m.category = ValueCategory::Lvalue;
    m.type = x.type;
    m.entity = e;
    m.evaluation = Constness::Constant;
    const struct Type record = type_table[x.type.unqualified()];
    if (record.kind == Type::Kind::LvalueReference ||
        record.kind == Type::Kind::RvalueReference) {
        /* [expr.type]/1: "If an expression initially has the type
           "reference to T", the type is adjusted to T prior to any further
           analysis." */
        m.type = record.operand;
        m.entity = {};
        m.evaluation = Constness::Unknown;
    }
    m.node = expression_node(SemanticNode::Kind::Entity, m, t, e.index());
    return AnalysisResult::WellFormed;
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
AnalysisResult SemanticAnalysis::qualified_conversion_function(
    QualifiedId n, SyntaxElement conversion, sema::Class c,
    ExpressionMeaning &m)
{
    if (is_namespace(c) || entity_table[c].kind != Entity::Kind::ClassType)
        return ill_formed(n,
                          "a conversion-function-id shall name a member of "
                          "a class",
                          "class.conv.fct");
    QualifiedType target;
    VTRY(r, conversion_type(conversion, target));
    require_complete(c);
    OwnedArray<sema::Function> functions;
    OwnedArray<sema::Declared> templates;
    if (!visible_conversion_functions(c, functions, templates) ||
        !templates.empty())
        return not_supported_because(n, "class.conv.fct",
                                     "a qualified conversion function name "
                                     "in a class with conversion templates");
    Optional<sema::Function> found = {};
    for (sema::Function f : functions) {
        if (signature(f).result() != target)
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
    return class_member_value(n, conversion.first_token(), found.value(), c, m);
}

} // namespace cplusplus
