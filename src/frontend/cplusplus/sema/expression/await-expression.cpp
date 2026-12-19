/*
 * await-expression.cpp: [expr.await] Await.
 *
 *     await-expression:
 *         co_await cast-expression
 *
 * The operand's awaiter (/3.2: the operand itself, or what its
 * operator co_await gives) and the type of the expression, the result of
 * the awaiter's await_resume ([expr.await]/3.5).  Not analysed yet: the
 * promise's await_transform (/3.2), await_ready and await_suspend, and
 * where the expression may appear ([expr.await]/2).
 */
#include "../../cplusplus-internal.h"
#include <array>

#include "frontend/cplusplus/sema.h"

namespace cplusplus
{

/*
 * [dcl.fct.def.coroutine]/5: "Let P be ... the promise type: the
 * qualified-id std::coroutine_traits<R, P1, ..., Pn>::promise_type", R the
 * return type and P1..Pn the parameter types ([dcl.fct.def.coroutine]/4: a
 * non-static member function's first is the class, as an lvalue (an rvalue
 * for a && member) reference of its cv).  Refused where it is not known:
 * a template's, a lambda's, std::coroutine_traits not declared.
 */
AnalysisResult SemanticAnalysis::coroutine_promise(SyntaxRef n,
                                                   ExpressionMeaning &promise)
{
    if (!function_state.active || !index_of(function_state.function))
        return not_supported_because(n, "expr.await",
                                     "an await expression outside a function");
    const EntityIndex fe = index_of(function_state.function);
    entity_table[fe].coroutine = true;
    const Entity &x = entity_table[fe];
    if (x.details().lambda || depends_on_template_parameter(x.type) ||
        x.explicit_object)
        return not_supported_because(
            n, "dcl.fct.def.coroutine",
            "the promise of a lambda, a template or an explicit object "
            "function");
    TemplateRef traits = 0;
    VTRY(r, std_class_template(n, "coroutine_traits", traits));
    if (!traits)
        return not_supported_because(n, "dcl.fct.def.coroutine",
                                     "std::coroutine_traits is not declared");
    const FunctionTemplate ft = function_templates[traits];
    if (ft.parameter_count != 2 ||
        !template_parameter_is_pack(ft.first_parameter + 1))
        return not_supported_because(
            n, "dcl.fct.def.coroutine",
            "a std::coroutine_traits of other parameters");
    const struct Type &function = type_table[x.type.unqualified()];
    OwnedArray<TemplateArgument> elements;
    if (x.nonstatic_member) {
        TemplateArgument object;
        object.kind = TemplateArgument::KindT::Type;
        QualifiedType self =
            QualifiedType::make(entity_table[x.enclosing].type.unqualified(),
                                object_cv(x.member_cv));
        if (x.member_ref == RefQualifier::Rvalue)
            object.type = QualifiedType::make(
                type_table.rvalue_reference_to(self), cv_none);
        else
            object.type = QualifiedType::make(
                type_table.lvalue_reference_to(self), cv_none);
        elements.append(object);
    }
    CheckedSpan<const QualifiedType> parameters =
        type_table.parameters(x.type.unqualified());
    for (uint32_t i = 0; i < function.parameter_count; i++) {
        TemplateArgument p;
        p.kind = TemplateArgument::KindT::Type;
        p.type = parameters[i];
        elements.append(p);
    }
    std::array<TemplateArgument, 2> arguments;
    arguments[0].kind = TemplateArgument::KindT::Type;
    arguments[0].type = function.operand;
    arguments[1] = make_pack({elements.data(), elements.size()});
    Optional<sema::Declared> traits_class;
    VTRY_SET(r,
             instantiate_class(n, traits, arguments.data(), 2, traits_class));
    require_complete(traits_class);
    if (!traits_class ||
        entity_table[traits_class].kind != Entity::Kind::ClassType)
        return not_supported_because(n, "dcl.fct.def.coroutine",
                                     "a coroutine_traits that is no class");
    bool ambiguous = false;
    Optional<sema::Declared> named = class_member_lookup(
        traits_class->to_class(),
        tokens.files.identifiers.intern("promise_type", 12) + 1, ambiguous);
    if (ambiguous || !named ||
        entity_table[named].kind != Entity::Kind::TypedefName)
        return not_supported_because(n, "dcl.fct.def.coroutine",
                                     "no promise_type member of the traits");
    QualifiedType type = entity_table[named].type;
    if (type_table[type.unqualified()].kind != Type::Kind::ClassType)
        return not_supported_because(n, "dcl.fct.def.coroutine",
                                     "a promise type that is no class");
    require_complete(type);
    promise = ExpressionMeaning();
    promise.type = type;
    promise.category = ValueCategory::Lvalue;
    promise.evaluation = Constness::NotConstant;
    promise.node = expression_node(SemanticNode::Kind::CoroutinePromise,
                                   promise, n.first_token());
    return AnalysisResult::WellFormed;
}

/*
 * [expr.await]/3.2: "a is the cast-expression if the await-expression was
 * implicitly produced by a yield-expression, an initial suspend point, or
 * a final suspend point.  Otherwise, the unevaluated operand of a
 * co_await is a ... a class member access of operator co_await, or the
 * name's ADL function, is o"; /3.5: "the await-expression has the same
 * type and value category as the await_resume call expression".
 */
AnalysisResult SemanticAnalysis::await_expression(AwaitExpression n,
                                                  ExpressionMeaning &m)
{
    ExpressionMeaning operand;
    VTRY(r, expression(first_element(n.elements(1)), operand));
    ExpressionMeaning awaiter = operand;
    TokenIndex at = n.first_token();
    /* /3.2: the promise's await_transform, if it has one, of the operand */
    ExpressionMeaning promise;
    VTRY_SET(r, coroutine_promise(n, promise));
    {
        bool ambiguous = false;
        uint32_t transform =
            tokens.files.identifiers.intern("await_transform", 15) + 1;
        Optional<sema::Declared> found =
            class_member_lookup(class_of(promise.type), transform, ambiguous);
        if (found && !ambiguous) {
            VTRY_SET(r, range_call(n, at, promise, transform, true, awaiter,
                                   operand));
        }
    }
    return await_awaiter(n, at, awaiter, m);
}

/* [expr.await]/3.3-3.5 of the operand after await_transform: its
   operator co_await, then await_resume */
AnalysisResult SemanticAnalysis::await_awaiter(SyntaxRef n, TokenIndex at,
                                               ExpressionMeaning awaiter,
                                               ExpressionMeaning &m)
{
    AnalysisResult r = AnalysisResult::WellFormed;
    if (type_table[awaiter.type.unqualified()].kind != Type::Kind::ClassType)
        return not_supported_because(n, "expr.await",
                                     "an operand that is no class object");
    require_complete(awaiter.type);
    {
        bool ambiguous = false;
        const sema::Class c = class_of(awaiter.type);
        uint32_t co_await_name = operator_name(co_await_operator);
        ExpressionMeaning source = awaiter;
        if (class_member_lookup(c, co_await_name, ambiguous) && !ambiguous) {
            VTRY_SET(r,
                     range_call(n, at, source, co_await_name, true, awaiter));
        }
    }
    if (type_table[awaiter.type.unqualified()].kind != Type::Kind::ClassType)
        return not_supported_because(n, "expr.await",
                                     "an awaiter that is no class object");
    require_complete(awaiter.type);
    /* /3.4: e is the awaiter, auto&& e = o: a variable of the coroutine's
       frame, a prvalue operand materialized as one */
    SemanticIndex declaration = {};
    ExpressionMeaning variable;
    ExpressionMeaning source = awaiter;
    /* (a prvalue: the awaiter itself; any other: a reference to it) */
    QualifiedType variable_type = placeholder_type(false);
    if (awaiter.category != ValueCategory::Prvalue)
        variable_type = QualifiedType::make(
            type_table.rvalue_reference_to(placeholder_type(false)), cv_none);
    VTRY_SET(r, exposition_variable(n, at, source, variable_type, false,
                                    declaration, variable));
    auto intern = [&](const char *name) {
        return tokens.files.identifiers.intern(name, strlen(name)) + 1;
    };
    /* /3.5: await_suspend's argument, "a handle to the current coroutine":
       std::coroutine_handle<P>, whose one pointer is the frame's address */
    ExpressionMeaning promise;
    VTRY_SET(r, coroutine_promise(n, promise));
    TemplateRef handle_template = 0;
    VTRY_SET(r, std_class_template(n, "coroutine_handle", handle_template));
    if (!handle_template)
        return not_supported_because(n, "support.coroutine",
                                     "std::coroutine_handle is not declared");
    TemplateArgument argument;
    argument.kind = TemplateArgument::KindT::Type;
    argument.type = promise.type;
    Optional<sema::Declared> handle_class;
    VTRY_SET(r,
             instantiate_class(n, handle_template, &argument, 1, handle_class));
    ExpressionMeaning handle;
    handle.type = entity_table[handle_class].type;
    require_complete(handle.type);
    handle.category = ValueCategory::Prvalue;
    handle.evaluation = Constness::NotConstant;
    handle.node =
        expression_node(SemanticNode::Kind::CoroutineHandle, handle, at);
    ExpressionMeaning ready, suspend, value;
    VTRY_SET(r,
             range_call(n, at, variable, intern("await_ready"), true, ready));
    VTRY_SET(r, range_call(n, at, variable, intern("await_suspend"), true,
                           suspend, handle));
    VTRY_SET(r,
             range_call(n, at, variable, intern("await_resume"), true, value));
    m = value;
    NodeOperands operands;
    operands.c = suspend.node;
    operands.d = value.node;
    m.node = expression_node(SemanticNode::Kind::Await, m, at, declaration,
                             ready.node, 0, &operands);
    return AnalysisResult::WellFormed;
}

/*
 * [dcl.fct.def.coroutine]/5: the calls of the coroutine f the ramp and the
 * final suspend make on its promise: p.get_return_object(), the awaits of
 * p.initial_suspend() and p.final_suspend(), p.unhandled_exception() if the
 * promise has it, and for a body that can end without a co_return
 * ([stmt.return.coroutine]/3) p.return_void() if it has it.  Whether the body
 * ends without one is not told: return_void is made when the promise has it.
 */
/*
 * [dcl.fct.def.coroutine]/9-12: the frame is allocated by the promise type's
 * operator new when it has one, called with the frame's size and then the
 * parameters as lvalues (*this first), else with the size alone; the global
 * one otherwise.  It is freed by the promise type's operator delete when it
 * has one: the sized form, else the unsized.  Nothing is recorded for the
 * global functions (the lowering calls them as before).
 */
AnalysisResult SemanticAnalysis::coroutine_allocation(
    SyntaxRef n, EntityIndex f, CheckedSpan<const uint32_t> parameters,
    const ExpressionMeaning &promise, CoroutineRecord &record)
{
    const sema::Class c = class_of(promise.type);
    TokenIndex at = n.first_token();
    OwnedArray<sema::Function> set;
    bool in_class = false;
    Optional<sema::Declared> templates;
    VTRY(r, allocation_functions(n, AllocationFunction::New, c, set, in_class,
                                 true, templates));
    if (in_class) {
        OwnedArray<ExpressionMeaning> lvalues;
        bool named = !parameters.empty();
        const uint32_t declared_count =
            type_table[entity_table[f].type.unqualified()].parameter_count;
        const uint32_t implicit = parameters.size() - declared_count;
        if (implicit) {
            ExpressionMeaning self;
            if (this_object(at, self, true) != AnalysisResult::WellFormed)
                named = false;
            else
                lvalues.append(self);
        }
        for (uint32_t index = implicit; index < parameters.size() && named;
             index++) {
            ExpressionMeaning one;
            if (!parameters[index] ||
                named_entity(at, declared_of(EntityIndex(parameters[index])),
                             one, false) != AnalysisResult::WellFormed)
                named = false;
            else
                lvalues.append(one);
        }
        /* the first attempt passes the parameters, the second the size
           alone */
        for (int attempt = 0; attempt < 2 && !record.allocation_function;
             attempt++) {
            if (attempt == 0 && (!named || lvalues.empty()))
                continue;
            OwnedArray<ExpressionMeaning> arguments;
            ExpressionMeaning size;
            size.type = QualifiedType::make(
                type_table.fundamental(size_fundamental_type()), cv_none);
            size.category = ValueCategory::Prvalue;
            size.evaluation = Constness::Constant;
            size.value = 0;
            size.node = expression_node(SemanticNode::Kind::Constant, size, at);
            arguments.append(size);
            if (attempt == 0)
                for (const ExpressionMeaning &e : lvalues)
                    arguments.append(e);
            OwnedArray<OverloadCandidate> candidates;
            OwnedArray<uint32_t> first_arguments;
            OwnedArray<TemplateArgument> all;
            for (sema::Function g : set) {
                OverloadCandidate k;
                k.function = g;
                k.type = entity_table[g].type;
                candidates.append(k);
                first_arguments.append(0);
            }
            if (templates)
                VTRY_SET(r, member_template_candidates(
                                n, templates.value(), false,
                                {arguments.data(), arguments.size()},
                                candidates, first_arguments, all));
            size_t chosen = 0;
            bool none_viable = false;
            VTRY_SET(r, best_viable_function(n, candidates, none_value,
                                             arguments, chosen, none_viable));
            if (none_viable)
                continue;
            Optional<sema::Declared> function;
            if (candidates[chosen].function)
                function = candidates[chosen].function.value();
            if (candidates[chosen].template_index) {
                const struct FunctionTemplate ft =
                    function_templates[candidates[chosen].template_index];
                VTRY_SET(r, instantiate(n, template_name_of(ft.entity),
                                        &all[first_arguments[chosen]],
                                        ft.parameter_count, function));
            }
            ExpressionMeaning call;
            VTRY_SET(r, call_function(n, at, function_of(index_of(function)),
                                      arguments, call));
            record.allocation = call.node;
            record.allocation_function = index_of(function);
        }
    }
    /* /12: the promise's operator delete */
    OwnedArray<sema::Function> frees;
    bool in_class_delete = false;
    VTRY_SET(r, allocation_functions(n, AllocationFunction::Delete, c, frees,
                                     in_class_delete, true));
    if (in_class_delete) {
        Optional<sema::Declared> function;
        bool sized = false;
        DeallocationLookup how = Deallocation::ClassComplete;
        how |= Deallocation::NoneIsFine;
        VTRY_SET(r, usual_deallocation(n, c, how, function, sized));
        if (function) {
            record.deallocation_function = index_of(function);
            record.deallocation_sized = sized;
            /* the function is used (and a template member's definition
               instantiated): its call, made by the destroy function with
               the frame's pointer and size */
            OwnedArray<ExpressionMeaning> arguments;
            ExpressionMeaning pointer;
            pointer.type = QualifiedType::make(
                type_table.pointer_to(QualifiedType::make(
                    type_table.fundamental(FundamentalType::Void), cv_none)),
                cv_none);
            pointer.category = ValueCategory::Prvalue;
            pointer.evaluation = Constness::NotConstant;
            pointer.node =
                expression_node(SemanticNode::Kind::Constant, pointer, at);
            arguments.append(pointer);
            if (sized) {
                ExpressionMeaning size;
                size.type = QualifiedType::make(
                    type_table.fundamental(size_fundamental_type()), cv_none);
                size.category = ValueCategory::Prvalue;
                size.evaluation = Constness::Constant;
                size.value = 0;
                size.node =
                    expression_node(SemanticNode::Kind::Constant, size, at);
                arguments.append(size);
            }
            ExpressionMeaning call;
            VTRY_SET(r, call_function(n, at, function_of(index_of(function)),
                                      arguments, call));
        }
    }
    return AnalysisResult::WellFormed;
}

AnalysisResult
SemanticAnalysis::coroutine_parts(SyntaxRef n, EntityIndex f,
                                  CheckedSpan<const uint32_t> parameters)
{
    CoroutineRecord record;
    record.function = f;
    ExpressionMeaning promise;
    VTRY(r, coroutine_promise(n, promise));
    record.promise = promise.type;
    TokenIndex at = n.first_token();
    /* the promise object: a variable of the frame, default-initialized
       ([dcl.fct.def.coroutine]/5: a constructor taking the parameters is
       not tried yet) */
    {
        const sema::Variable v =
            make_automatic_variable(current_scope, 0, promise.type);
        bool constructed = false;
        /* /5: "If a viable constructor is found" taking the parameters as
           lvalues, it is used, otherwise the default constructor */
        bool with_parameters = false;
        if (!parameters.empty()) {
            OwnedArray<ExpressionMeaning> arguments;
            bool named = true;
            const uint32_t declared_count =
                type_table[entity_table[f].type.unqualified()].parameter_count;
            const uint32_t implicit = parameters.size() - declared_count;
            if (implicit) {
                /* [dcl.fct.def.coroutine]/4: *this first */
                ExpressionMeaning self;
                AnalysisResult th = this_object(at, self, true);
                if (th != AnalysisResult::WellFormed)
                    named = false;
                else
                    arguments.append(self);
            }
            for (uint32_t index = implicit; index < parameters.size() && named;
                 index++) {
                uint32_t p = parameters[index];
                ExpressionMeaning one;
                AnalysisResult got = AnalysisResult::IllFormed;
                if (p)
                    got = named_entity(at, declared_of(EntityIndex(p)), one,
                                       false);
                if (!p || got != AnalysisResult::WellFormed) {
                    named = false;
                    break;
                }
                arguments.append(one);
            }
            if (named) {
                InitializedValue value;
                VTRY(tried, try_substitution(
                                [&]() {
                                    AnalysisResult cr = construct(
                                        n, promise.type, arguments, {}, value);
                                    return cr;
                                },
                                with_parameters));
                if (with_parameters) {
                    entity_table[v].definition = value.node;
                    constructed = true;
                }
            }
        }
        if (!with_parameters) {
            VTRY_SET(r, default_initialize_variable(n, v, promise.type, false,
                                                    constructed));
        }
        record.promise_variable = v.index();
        record.promise_declaration =
            statement_node(SemanticNode::Kind::DeclarationStatement, at,
                           v.index(), entity_table[v].definition);
    }
    auto intern = [&](const char *name) {
        return tokens.files.identifiers.intern(name, strlen(name)) + 1;
    };
    auto has = [&](const char *name) {
        bool ambiguous = false;
        return class_member_lookup(class_of(promise.type), intern(name),
                                   ambiguous) &&
               !ambiguous;
    };
    /* /6: "If both are found, the program is ill-formed" */
    if (has("return_void") && has("return_value"))
        return ill_formed(n,
                          "return_void and return_value are looked up in the "
                          "scope of the promise type: if both are found, the "
                          "program is ill-formed",
                          "dcl.fct.def.coroutine");
    ExpressionMeaning call;
    if (!has("get_return_object"))
        return not_supported_because(n, "dcl.fct.def.coroutine",
                                     "a promise with no get_return_object");
    VTRY_SET(
        r, range_call(n, at, promise, intern("get_return_object"), true, call));
    record.get_return_object = call.node;
    const std::array<const char *, 2> suspends = {"initial_suspend",
                                                  "final_suspend"};
    const std::array<SemanticIndex *, 2> nodes = {&record.initial_suspend,
                                                  &record.final_suspend};
    for (size_t i = 0; i < 2; i++) {
        ExpressionMeaning suspend;
        if (!has(suspends[i]))
            return not_supported_because(n, "dcl.fct.def.coroutine",
                                         "a promise with no initial_suspend "
                                         "or final_suspend");
        VTRY_SET(
            r, range_call(n, at, promise, intern(suspends[i]), true, suspend));
        ExpressionMeaning awaited;
        VTRY_SET(r, await_awaiter(n, at, suspend, awaited));
        *nodes[i] = awaited.node;
    }
    if (has("unhandled_exception")) {
        VTRY_SET(r, range_call(n, at, promise, intern("unhandled_exception"),
                               true, call));
        record.unhandled_exception = call.node;
    }
    if (has("return_void")) {
        VTRY_SET(r,
                 range_call(n, at, promise, intern("return_void"), true, call));
        record.return_void = call.node;
    }
    VTRY_SET(r, coroutine_allocation(n, f, parameters, promise, record));
    /* [dcl.fct.def.coroutine]/13: "For each parameter of class type, a copy
       is created ... initialized with an xvalue referring to the parameter":
       the move constructor (or the copy one); the body names the copy */
    {
        const uint32_t declared_count =
            type_table[entity_table[f].type.unqualified()].parameter_count;
        const uint32_t implicit = parameters.size() - declared_count;
        for (uint32_t index = implicit; index < parameters.size(); index++) {
            const EntityIndex p = EntityIndex(parameters[index]);
            if (!p)
                continue;
            const QualifiedType t = entity_table[p].type;
            if (type_table[t.unqualified()].kind != Type::Kind::ClassType)
                continue;
            ExpressionMeaning from;
            VTRY_SET(r, named_entity(at, declared_of(p), from, false));
            from.category = ValueCategory::Xvalue;
            from.node = semantics.with(from.node, [&](SemanticNode &changed) {
                changed.category = ValueCategory::Xvalue;
            });
            OwnedArray<ExpressionMeaning> arguments;
            arguments.append(from);
            InitializedValue value;
            VTRY_SET(r,
                     construct(n, QualifiedType::make(t.unqualified(), cv_none),
                               arguments, {}, value));
            coroutine_parameters.append(
                {.function = f, .parameter = p, .construct = value.node});
        }
    }
    coroutine_records.append(record);
    return AnalysisResult::WellFormed;
}

/*
 * [expr.yield]/1: "A yield-expression ... is equivalent to the expression
 * co_await p.yield_value(e)", await_transform not applying ([expr.await]/3.2:
 * not for an await-expression a yield-expression produced).
 */
AnalysisResult SemanticAnalysis::yield_expression(YieldExpression n,
                                                  ExpressionMeaning &m)
{
    SyntaxElement operand = first_element(n.elements(1));
    TokenIndex at = n.first_token();
    ExpressionMeaning promise;
    VTRY(r, coroutine_promise(n, promise));
    ExpressionMeaning yielded;
    uint32_t name = tokens.files.identifiers.intern("yield_value", 11) + 1;
    if (operand.is(SyntaxKind::BracedInitList)) {
        VTRY_SET(r,
                 range_call(n, at, promise, name, true, yielded, {}, operand));
    } else {
        ExpressionMeaning value;
        VTRY_SET(r, expression(operand, value));
        VTRY_SET(r, range_call(n, at, promise, name, true, yielded, value));
    }
    return await_awaiter(n, at, yielded, m);
}

} // namespace cplusplus
