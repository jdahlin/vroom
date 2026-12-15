/*
 * closure-type.cpp: [expr.prim.lambda.closure] Closure types:
 * a closure type completed after its lambda's body (lambda-expression.cpp
 * makes it, with its function call operator; the captures' members are
 * lambda-capture.cpp's), and the conversion function of a lambda
 * without a lambda-capture (/7, /11).
 *
 * The closure type's layout, special member functions and their
 * definitions are a class's (abi/itanium/layout.cpp, constructor.cpp).
 * /13's deleted copy assignment operator and the default constructor a
 * closure type with a lambda-capture does not have are deleted ones (a
 * use is an error).  Not analysed: the conversion function of a variadic
 * lambda.
 */
#include "../../cplusplus-internal.h"
#include "frontend/cplusplus/sema.h"

namespace cplusplus
{

AnalysisResult SemanticAnalysis::closure_class(EntityIndex c, SyntaxRef n,
                                               bool has_capture)
{
    /* [expr.prim.lambda.closure]/13: "The closure type associated with a
       lambda-expression has no default constructor if the
       lambda-expression has a lambda-capture and a defaulted default
       constructor otherwise. ... It has a deleted copy assignment
       operator if the lambda-expression has a lambda-capture and
       defaulted copy and move assignment operators otherwise" (before
       C++20 every closure type has neither: a use is an error either
       way) */
    if (has_capture || !tokens.files.behavior.has(
                           LanguageFeature::DefaultConstructibleLambdas)) {
        entity_table[c].implicit_default_deleted = true;
        entity_table[c].closure_assignment_deleted = true;
    }
    /* [class.mem]/7: complete, its members laid out ([abi:class-types]) */
    const char *rule = "";
    if (tokens.files.behavior.microsoft_abi)
        rule = microsoft_class_layout_apply(*this, c);
    else
        rule = itanium_class_layout(*this, c);
    if (rule[0])
        return not_supported_because(
            n, rule, "a closure type the class layout cannot place");
    VTRY(r, implicit_special_members(c, n));
    /* the definitions are analysed as functions of their own: the
       enclosing function's state aside meanwhile (class_definition) */
    FunctionContext enclosing_function = std::move(function_state);
    function_state = FunctionContext();
    OwnedArray<EntityIndex> enclosing_block_variables =
        static_cast<OwnedArray<EntityIndex> &&>(block_variables);
    block_variables = OwnedArray<EntityIndex>();
    ScopedValue in_scope(current_scope);
    ScopedValue in_declaration(current_declaration);
    /* (a generic lambda's conversion function template is not
       declared) */
    EntityIndex call = entity_table[c].details().call_operator;
    if (!has_capture && entity_table[call].kind == Entity::Kind::Function)
        r = closure_conversion(c, call, n);
    if (r == AnalysisResult::WellFormed)
        r = implicit_definitions(c, n);
    function_state = std::move(enclosing_function);
    block_variables =
        static_cast<OwnedArray<EntityIndex> &&>(enclosing_block_variables);
    return r;
}

/*
 * [expr.prim.lambda.closure]/7: "The closure type for a non-generic
 * lambda-expression with no lambda-capture whose constraints (if any) are
 * satisfied has a conversion function to pointer to function with C++
 * language linkage having the same parameter and return types as the
 * closure type's function call operator. ... The value returned by this
 * conversion function is the address of a function F that, when invoked,
 * has the same effect as invoking the closure type's function call
 * operator on a default-constructed instance of the closure type."  /11:
 * "The conversion function or conversion function template is public,
 * constexpr, non-virtual, non-explicit, const, and has a non-throwing
 * exception specification".  F is [impl.clang]'s static member function
 * __invoke, which calls the function call operator on an object of its
 * own (the closure has no members), its parameters forwarded.
 */
AnalysisResult
SemanticAnalysis::closure_conversion(EntityIndex c, EntityIndex call,
                                     SyntaxRef n,
                                     Optional<EntityIndex &> out_conversion)
{
    QualifiedType function_type = entity_table[call].type;
    const struct Type f = type_table[function_type.unqualified()];
    /* (no conversion function for one with a C variadic parameter list or
       a return type not deduced yet: converting such a closure to a pointer
       finds none; a call of it, libstdc++'s [](V &v, ...) -> V & {...}(v),
       needs none) */
    if (f.variadic || contains_placeholder(f.operand))
        return AnalysisResult::WellFormed;
    TokenIndex at = n.first_token();
    static constexpr char invoke_spelling[] = "__invoke";
    uint32_t invoke_name =
        tokens.pp.identifier(invoke_spelling, sizeof invoke_spelling - 1) + 1;
    EntityIndex invoke =
        entity_table.make(Entity::Kind::Function, invoke_name, c);
    entity_table[invoke].type = function_type;
    entity_table[invoke].inline_ = true;
    entity_table[invoke].defined = true;
    entity_table.add_declaration(invoke, n);
    if (!entity_table.find(c, invoke_name))
        entity_table.bind(c, invoke_name, invoke);
    QualifiedType pointer =
        QualifiedType::make(type_table.pointer_to(function_type), cv_none);
    bool non_throwing = tokens.files.behavior.has(
        LanguageFeature::ExceptionSpecificationInType);
    uint32_t conversion_name = conversion_function_name();
    EntityIndex conversion =
        entity_table.make(Entity::Kind::Function, conversion_name, c);
    entity_table[conversion].type = QualifiedType::make(
        type_table.function(pointer, {}, false, non_throwing), cv_none);
    entity_table[conversion].nonstatic_member = true;
    entity_table[conversion].member_cv = cv_const;
    entity_table[conversion].conversion_function = true;
    /* /11: constexpr from C++17 */
    entity_table[conversion].constexpr_ =
        tokens.files.behavior.edition >= StandardEdition::Cplusplus17;
    entity_table[conversion].immediate = entity_table[call].immediate;
    entity_table[conversion].inline_ = true;
    entity_table[conversion].defined = true;
    entity_table.add_declaration(conversion, n);
    /* [expr.prim.lambda.closure]/8: for a generic lambda's conversion
       function template specialization, give __invoke and the conversion
       operator their template specialization records so Itanium mangling
       matches clang's __invoke<T...>(T...) and operator auto(*)(T...)<T...>() */
    if (uint32_t call_inst = entity_table[call].instantiation.number()) {
        const InstantiationRecord orig =
            instantiations[InstantiationRef::from_number(call_inst)];
        EntityIndex call_tmpl = orig.template_entity;
        QualifiedType pat_type = entity_table[call_tmpl].type;

        EntityIndex inv_tmpl =
            entity_table.make(Entity::Kind::TemplateEntity, invoke_name, c);
        entity_table[inv_tmpl].type = pat_type;
        entity_table[inv_tmpl].template_record =
            entity_table[call_tmpl].template_record;
        InstantiationRecord inv_rec = orig;
        inv_rec.template_entity = inv_tmpl;
        inv_rec.specialization = invoke;
        instantiations.append(inv_rec);
        entity_table[invoke].instantiation =
            InstantiationRef::at(instantiations.size() - 1);

        QualifiedType pat_ptr =
            QualifiedType::make(type_table.pointer_to(pat_type), cv_none);
        EntityIndex conv_tmpl =
            entity_table.make(Entity::Kind::TemplateEntity, conversion_name, c);
        entity_table[conv_tmpl].type = QualifiedType::make(
            type_table.function(pat_ptr, {}, false, non_throwing), cv_none);
        entity_table[conv_tmpl].nonstatic_member = true;
        entity_table[conv_tmpl].member_cv = cv_const;
        entity_table[conv_tmpl].conversion_function = true;
        entity_table[conv_tmpl].template_record =
            entity_table[call_tmpl].template_record;
        InstantiationRecord conv_rec = orig;
        conv_rec.template_entity = conv_tmpl;
        conv_rec.specialization = conversion;
        instantiations.append(conv_rec);
        entity_table[conversion].instantiation =
            InstantiationRef::at(instantiations.size() - 1);
    }
    if (EntityIndex existing = entity_table.find(c, conversion_name)) {
        entity_table.set(entity_table[conversion],
                         &EntityDetails::next_overload,
                         entity_table[existing].details().next_overload);
        entity_table.set(entity_table[existing], &EntityDetails::next_overload,
                         conversion);
    } else {
        entity_table.bind(c, conversion_name, conversion);
    }
    if (out_conversion)
        out_conversion.value() = conversion;

    /* __invoke: its parameters, an object of the closure type, and the
       call operator's call on it, returned */
    SynthesizedFunction sf;
    begin_synthesized(sf, invoke, f.operand, QualifiedType());
    OwnedArray<SemanticIndex> arguments;
    for (uint32_t i = 0; i < f.parameter_count; i++) {
        QualifiedType t = type_table.parameters(function_type.unqualified())[i];
        EntityIndex p = synthesized_variable(sf, t, true);
        /* forwarded: a reference parameter as what it is bound to, an
           rvalue reference's and a class's as an xvalue */
        const struct Type record = type_table[t.unqualified()];
        ExpressionMeaning a;
        a.type = t;
        a.category = ValueCategory::Lvalue;
        a.entity = p;
        if (record.kind == Type::Kind::LvalueReference ||
            record.kind == Type::Kind::RvalueReference) {
            a.type = record.operand;
            a.entity = 0;
        }
        if ((record.kind == Type::Kind::RvalueReference &&
             type_table[record.operand.unqualified()].kind !=
                 Type::Kind::Function) ||
            record.kind == Type::Kind::ClassType)
            a.category = ValueCategory::Xvalue;
        a.evaluation = Constness::NotConstant;
        a.node = expression_node(SemanticNode::Kind::Entity, a, at, p.index());
        if (record.kind == Type::Kind::ClassType &&
            !passes_in_registers(record.entity)) {
            /* [impl.clang] a class passed by address ([abi:calls]) is
               handed on as the call operator's parameter object itself,
               no copy or move: its caller destroys it */
            a.node = semantics.with(
                a.node, [&](SemanticNode &changed) { changed.op = 1; });
            arguments.append(a.node);
            continue;
        }
        VTRY_VALUE(value, initialize_with(n, a, t, InitForm::Copy));
        arguments.append(value.node);
    }
    EntityIndex object = synthesized_variable(sf, entity_table[c].type, false);
    SemanticIndex declared = statement_node(
        SemanticNode::Kind::DeclarationStatement, at, object.index());
    ExpressionMeaning o;
    o.type = entity_table[c].type;
    o.category = ValueCategory::Lvalue;
    o.entity = object;
    o.evaluation = Constness::NotConstant;
    o.node = expression_node(SemanticNode::Kind::Entity, o, at, object.index());
    o.type = QualifiedType::make(
        type_table.pointer_to(QualifiedType::make(
            entity_table[c].type.unqualified(), entity_table[call].member_cv)),
        cv_none);
    o.category = ValueCategory::Prvalue;
    o.entity = 0;
    o.node = expression_node(SemanticNode::Kind::Address, o, at, o.node);
    ExpressionMeaning callee;
    callee.type = function_type;
    callee.category = ValueCategory::Lvalue;
    callee.evaluation = Constness::Constant;
    callee.entity = call;
    SemanticIndex callee_node =
        expression_node(SemanticNode::Kind::Entity, callee, at, call.index());
    ExpressionMeaning result;
    call_result(f.operand, result);
    result.evaluation = Constness::NotConstant;
    result.node = expression_node(SemanticNode::Kind::Call, result, at,
                                  callee_node, o.node);
    semantics.set_list(result.node, {arguments.data(), arguments.size()});
    SemanticIndex statement = {};
    if (fundamental_of(f.operand) == FundamentalType::Void) {
        statement = statement_node(SemanticNode::Kind::ExpressionStatement, at,
                                   result.node);
    } else {
        VTRY_VALUE(value,
                   initialize_with(n, result, f.operand, InitForm::Copy));
        statement =
            statement_node(SemanticNode::Kind::ReturnStatement, at, value.node);
    }
    SemanticIndex items[2] = {declared, statement};
    SemanticIndex block = statement_node(SemanticNode::Kind::Block, at);
    semantics.set_list(block, {items, 2});
    finish_synthesized(sf, current_declaration, at, block);

    /* the conversion function: __invoke's address */
    begin_synthesized(
        sf, conversion, pointer,
        QualifiedType::make(type_table.pointer_to(QualifiedType::make(
                                entity_table[c].type.unqualified(), cv_const)),
                            cv_none));
    ExpressionMeaning named;
    named.type = function_type;
    named.category = ValueCategory::Lvalue;
    named.evaluation = Constness::Constant;
    named.entity = invoke;
    named.node =
        expression_node(SemanticNode::Kind::Entity, named, at, invoke.index());
    VTRY_VALUE(value, initialize_with(n, named, pointer, InitForm::Copy));
    statement =
        statement_node(SemanticNode::Kind::ReturnStatement, at, value.node);
    block = statement_node(SemanticNode::Kind::Block, at);
    semantics.set_list(block, {&statement, 1});
    finish_synthesized(sf, current_declaration, at, block);
    return AnalysisResult::WellFormed;
}

/*
 * [expr.prim.lambda.closure]/8: a generic lambda without a lambda-capture
 * has a conversion function template to pointer to function: deduce the
 * call operator template's arguments from the target function pointer's
 * parameters, instantiate the call operator, synthesize __invoke and the
 * conversion function, and convert m through it.
 */
AnalysisResult
SemanticAnalysis::generic_closure_conversion(EntityIndex c, QualifiedType to,
                                             SyntaxRef at, ExpressionMeaning &m)
{
    if (entity_table[c].member_count != 0)
        return not_supported_because(
            at, "expr.prim.lambda.closure",
            "a function pointer conversion of a generic lambda with captures");
    const struct Type to_ptr = type_table[to.unqualified()];
    if (to_ptr.kind != Type::Kind::Pointer)
        return not_supported_because(
            at, "expr.prim.lambda.closure",
            "a generic lambda converted to a type that is not a pointer");
    const struct Type to_fn = type_table[to_ptr.operand.unqualified()];
    if (to_fn.kind != Type::Kind::Function || to_fn.variadic)
        return not_supported_because(
            at, "expr.prim.lambda.closure",
            "a generic lambda converted to no non-variadic function pointer");
    EntityIndex call_tpl = entity_table[c].details().call_operator;
    TemplateRef ft = entity_table[call_tpl].template_record;
    if (!ft)
        return not_supported_because(
            at, "expr.prim.lambda.closure",
            "a generic lambda whose call operator is not a template");
    const FunctionTemplate f = function_templates[ft];
    const struct Type pat_fn =
        type_table[entity_table[f.entity].type.unqualified()];
    if (pat_fn.kind != Type::Kind::Function || pat_fn.variadic ||
        pat_fn.parameter_count != to_fn.parameter_count)
        return not_supported_because(at, "expr.prim.lambda.closure",
                                     "a generic lambda's call operator not "
                                     "matching the pointer's parameters");
    CheckedSpan<const QualifiedType> pat_params =
        type_table.parameters(entity_table[f.entity].type.unqualified());
    CheckedSpan<const QualifiedType> to_params =
        type_table.parameters(to_ptr.operand.unqualified());
    OwnedArray<TemplateArgument> values;
    OwnedArray<bool> set;
    for (uint32_t i = 0; i < f.parameter_count; i++) {
        values.append(TemplateArgument());
        set.append(false);
    }
    for (uint32_t i = 0; i < pat_fn.parameter_count; i++)
        if (!deduce_type(pat_params[i], to_params[i], values, set, false))
            return not_supported_because(at, "expr.prim.lambda.closure",
                                         "a generic lambda conversion whose "
                                         "template arguments are not deduced");
    VTRY(dr, default_template_arguments(at, ft, values, set));
    EntityIndex call = 0;
    VTRY(ir, instantiate(at, call_tpl, values.data(), values.size(), call));
    if (!call)
        return not_supported_because(
            at, "expr.prim.lambda.closure",
            "a generic lambda conversion that instantiated no call operator");
    const struct Type inst_fn =
        type_table[entity_table[call].type.unqualified()];
    if (inst_fn.kind != Type::Kind::Function ||
        !(inst_fn.operand == to_fn.operand) ||
        inst_fn.parameter_count != to_fn.parameter_count)
        return ill_formed(at,
                          "an instantiated lambda call operator "
                          "with another type than the target",
                          "expr.prim.lambda.closure");
    CheckedSpan<const QualifiedType> inst_params =
        type_table.parameters(entity_table[call].type.unqualified());
    for (uint32_t i = 0; i < inst_fn.parameter_count; i++)
        if (!(inst_params[i] == to_params[i]))
            return not_supported_because(at, "expr.prim.lambda.closure",
                                         "an instantiated lambda call operator "
                                         "with other parameter types");
    FunctionContext enclosing_function = std::move(function_state);
    function_state = FunctionContext();
    OwnedArray<EntityIndex> enclosing_block_variables =
        static_cast<OwnedArray<EntityIndex> &&>(block_variables);
    block_variables = OwnedArray<EntityIndex>();
    EntityIndex enclosing_scope = current_scope;
    SyntaxRef declaration = current_declaration;
    EntityIndex conversion = 0;
    size_t refusals_before = unsupported.size();
    AnalysisResult r = closure_conversion(c, call, at, conversion);
    function_state = std::move(enclosing_function);
    block_variables =
        static_cast<OwnedArray<EntityIndex> &&>(enclosing_block_variables);
    current_scope = enclosing_scope;
    current_declaration = declaration;
    if (r != AnalysisResult::WellFormed || !conversion)
        return not_supported_since(
            at, "expr.prim.lambda.closure",
            "a generic lambda whose conversion function could not be made",
            refusals_before);
    TokenIndex tok = at.first_token();
    ExpressionMeaning obj = m;
    /* [over.match.funcs]/4, [over.best.ics]/6: the conversion function's
       implicit object parameter binds to the closure object itself, not
       to a copy of it: a glvalue the standard conversion read
       ([conv.lval]) is the object expression */
    if (obj.node &&
        semantics[obj.node].kind == SemanticNode::Kind::Conversion &&
        semantics[obj.node].conversion() == ConversionKind::LvalueToRvalue)
        obj.node =
            semantics[obj.node].as<SemanticNode::Kind::Conversion>().operand();
    QualifiedType this_ptr =
        QualifiedType::make(type_table.pointer_to(QualifiedType::make(
                                entity_table[c].type.unqualified(), cv_const)),
                            cv_none);
    SemanticIndex this_node =
        expression_node(SemanticNode::Kind::Address,
                        ExpressionMeaning{.type = this_ptr,
                                          .category = ValueCategory::Prvalue,
                                          .evaluation = Constness::NotConstant},
                        tok, obj.node);
    ExpressionMeaning callee;
    callee.type = entity_table[conversion].type;
    callee.category = ValueCategory::Lvalue;
    callee.evaluation = Constness::Constant;
    callee.entity = conversion;
    SemanticIndex callee_node = expression_node(
        SemanticNode::Kind::Entity, callee, tok, conversion.index());
    m = ExpressionMeaning();
    m.type = QualifiedType::make(to.unqualified(), cv_none);
    m.category = ValueCategory::Prvalue;
    /* (the conversion function is constexpr, [expr.prim.lambda.closure]/11:
       the evaluator decides) */
    m.evaluation = Constness::Unknown;
    m.node = expression_node(SemanticNode::Kind::Call, m, tok, callee_node,
                             this_node);
    return AnalysisResult::WellFormed;
}

} // namespace cplusplus
