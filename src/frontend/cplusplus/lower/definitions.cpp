/* definitions.cpp: definitions: functions, variables, the translation unit (lower-internal.h) */
#include "common/int128.h"
#include <algorithm>

#include "codegen/x86-stencil.h"
#include "lower-internal.h"

namespace cplusplus::lowering
{

bool CLowering::definition_body(EntityIndex e, uint32_t s, int variant)
{
    const Entity &x = analysis.entity_table[e];
    const SemanticNode &body = node(x.definition);
    if (x.details().target_features) {
        const char *features =
            analysis.target_strings.data() + x.details().target_features - 1;
        cc::ast_builder_symbol_target(c, s, features, strlen(features));
    }
    labels.clear();
    label_paths.clear();
    label_paths_made = false;
    function_root = body.as<SemanticNode::Kind::FunctionBody>().block();
    in_function = true;
    defining_symbol = s;
    body_may_throw = false;
    throwing_callees.clear();
    /* every parameter has a symbol, an unnamed one too */
    OwnedArray<uint32_t> parameters;
    const struct Type &f = record(x.type);
    CheckedSpan<const QualifiedType> types =
        analysis.type_table.parameters(x.type.unqualified());
    CheckedSpan<const uint32_t> items = analysis.semantics.items(
        body.as<SemanticNode::Kind::FunctionBody>().parameters_first());
    /* a member function's this comes first */
    uint32_t implicit = 0;
    if (body.as<SemanticNode::Kind::FunctionBody>().parameters_count() >
        f.parameter_count)
        implicit =
            body.as<SemanticNode::Kind::FunctionBody>().parameters_count() -
            f.parameter_count;
    for (uint32_t i = 0;
         i < body.as<SemanticNode::Kind::FunctionBody>().parameters_count();
         i++) {
        uint32_t p = 0;
        if (items[i])
            p = symbol(entity_index_in(items[i]), body.at);
        else if (i >= implicit)
            p = c_local(c, parameter_type(types[i - implicit], body.at));
        if (!p)
            return fail("a parameter", body.at);
        cc::ast_builder_symbol_flags_add(c, p, cc::AstSymbolFlagParameter);
        /* -g: a member function's object parameter */
        if (i < implicit)
            cc::ast_builder_symbol_debug_name(c, p, "this", 4);
        parameters.append(p);
    }
    structor_variant = variant;
    structor_class = 0;
    structor_this = 0;
    vtt_parameter = 0;
    if (variant) {
        structor_class = x.enclosing;
        structor_this = entity_index_in(items[0]);
    }
    if (variant == 2) {
        /* the VTT parameter after this */
        vtt_parameter =
            c_local(c, pointer_to(cc::ast_builder_type_pointer(c, void_type)));
        cc::ast_builder_symbol_flags_add(c, vtt_parameter,
                                         cc::AstSymbolFlagParameter);
        OwnedArray<uint32_t> with_vtt;
        for (uint32_t i = 0; i < parameters.size(); i++) {
            with_vtt.append(parameters[i]);
            if (!i)
                with_vtt.append(vtt_parameter);
        }
        parameters.clear();
        for (uint32_t p : with_vtt)
            parameters.append(p);
    }
    live.clear();
    named_return = 0;
    returned_in_place = QualifiedType();
    result_local = 0;
    /* declarations the whole body is inside */
    OwnedArray<uint32_t> opening;
    if (built_in_place(f.operand)) {
        returned_in_place = f.operand;
        if (result_in_memory(f.operand)) {
            /* (the inliners do not follow the result object) */
            cc::ast_builder_symbol_flags_add(c, s, cc::AstSymbolFlagNoinline);
        } else {
            result_local = c_local(c, type(f.operand, body.at));
            opening.append(c_declare(c, result_local));
        }
        named_return = analysis.named_return_variable(
            body.as<SemanticNode::Kind::FunctionBody>().block());
    }
    /* [impl.clang] the parameters destroyed here, not by the caller: after
       the body, last declared first.  An inheriting constructor hands its
       own on to the constructor it inherits, which destroys them */
    if (!x.details().inherited_constructor)
        for (uint32_t i = implicit;
             i < body.as<SemanticNode::Kind::FunctionBody>().parameters_count();
             i++) {
            QualifiedType t = types[i - implicit];
            if (!analysis.destroyed_by_callee(t))
                continue;
            QualifiedType element;
            EntityIndex destructor = analysis.element_destructor(t, element);
            /* (the VTT parameter is after this) */
            uint32_t at = i;
            if (variant == 2 && i)
                at++;
            ScopeRecord r;
            r.kind = ScopeRecord::Kind::Object;
            r.symbol = parameters[at];
            r.object_type = t;
            if (items[i])
                r.owner = entity_index_in(items[i]);
            cc::ast_builder_symbol_flags_add(c, r.symbol,
                                             cc::AstSymbolFlagAddressTaken);
            if (destructor)
                r.guard =
                    guard_object(r.symbol, t, destructor, body.at, opening);
            live.append(r);
        }
    size_t parameter_objects = live.size();
    if (body.as<SemanticNode::Kind::FunctionBody>().destructions()) {
        ScopeRecord r;
        r.kind = ScopeRecord::Kind::Subobjects;
        r.symbol =
            body.as<SemanticNode::Kind::FunctionBody>().destructions().index();
        live.append(r);
    }
    OwnedArray<uint32_t> initializations, ending;
    destruction_guards.clear();
    if (cc::ast_builder_options(c)->vir_aid.cxx_vir == 2 &&
        cc::ast_builder_options(c)->vir_aid.cxx_skip_body) {
        /* the direct builder only: no C body, but the static locals'
           definitions (their symbols hold their initializers) */
        define_static_locals(
            body.as<SemanticNode::Kind::FunctionBody>().block());
        /* (a function-try-block's handlers, [except.pre]/1) */
        if (body.as<SemanticNode::Kind::FunctionBody>().handlers()) {
            const SemanticNode &handlers =
                node(body.as<SemanticNode::Kind::FunctionBody>().handlers());
            NodeList catches = analysis.semantics.nodes(
                handlers.as<SemanticNode::Kind::TryStatement>()
                    .handlers_first());
            for (uint32_t i = 0;
                 i < handlers.as<SemanticNode::Kind::TryStatement>()
                         .handlers_count();
                 i++)
                define_static_locals(catches[i]);
        }
        if (*failure.what)
            return false;
        uint32_t empty = block();
        cc::ast_builder_node_location(
            c, empty,
            tokens.location(
                node(body.as<SemanticNode::Kind::FunctionBody>().block()).at));
        struct cc::Node &nb = cc::ast_builder_ast(c)->nodes[empty];
        auto n = parameters.size();
        nb.a = cc::ast_builder_list(c, parameters.data(), n);
        nb.aux = static_cast<uint16_t>(n);
        cc::ast_builder_symbol_body(c, s, empty);
        cc::ast_builder_symbol_flags_add(c, s, cc::AstSymbolFlagDefined);
        live.clear();
        in_function = false;
        defining_symbol = 0;
        structor_variant = 0;
        structor_class = 0;
        structor_this = 0;
        vtt_parameter = 0;
        /* -Wpsabi of the definition: its sites, not its statements */
        psabi_definition(e, s, body, parameters);
        return direct_function(e, s, body.at, variant);
    }
    if (body.as<SemanticNode::Kind::FunctionBody>().destructions()) {
        /* (in the scope the destructions are in) */
        guard_subobjects(
            body.as<SemanticNode::Kind::FunctionBody>().destructions(), ending);
        if (*failure.what)
            return false;
    }
    if (body.as<SemanticNode::Kind::FunctionBody>().member_initializers()) {
        member_initializations(
            body.as<SemanticNode::Kind::FunctionBody>().member_initializers(),
            initializations);
        if (*failure.what)
            return false;
    }
    uint32_t block_node = scoped_block(
        node(body.as<SemanticNode::Kind::FunctionBody>().block()), 0);
    if (!initializations.empty()) {
        /* the member initializations, then the body; the guards are
           cleared where the constructor is left normally */
        initializations.append(block_node);
        for (size_t i = live.size(); i-- > 0;)
            if (live[i].kind == ScopeRecord::Kind::Constructed)
                initializations.append(
                    c_statement(c, guard_clear(live[i].guard)));
        block_node = block(initializations);
    }
    if (body.as<SemanticNode::Kind::FunctionBody>().destructions()) {
        /* [class.dtor]/13: after the body, the members and bases */
        ending.append(block_node);
        ending.append(subobject_destructions(
            body.as<SemanticNode::Kind::FunctionBody>().destructions()));
        block_node = block(ending);
    }
    destruction_guards.clear();
    if (body.as<SemanticNode::Kind::FunctionBody>().handlers() &&
        !*failure.what) {
        /* [except.pre]/1: a function-try-block's handlers around the member initializations, the body and
           a destructor's destruction of the subobjects; [except.handle]/11: in the parameters' scope.
           [except.ctor]/3: the subobjects constructed are destroyed while unwinding, before the handler
           is entered (their guards are inside the try) */
        live.resize(parameter_objects);
        block_node = guarded_by_handlers(
            block_node,
            node(body.as<SemanticNode::Kind::FunctionBody>().handlers()),
            x.special == Entity::SpecialMember::Constructor ||
                x.special == Entity::SpecialMember::Destructor);
        if (!block_node)
            return false;
        block_node = block(&block_node, 1);
    }
    if (parameter_objects || !opening.empty()) {
        live.resize(parameter_objects);
        OwnedArray<uint32_t> whole;
        for (uint32_t o : opening)
            whole.append(o);
        whole.append(block_node);
        destroy(0, whole, body.at);
        live.clear();
        block_node = block(whole);
    }
    ThrowRecord made;
    made.function = e;
    made.direct = body_may_throw;
    made.symbol = defining_symbol;
    made.first = throw_record_callees.size();
    made.count = throwing_callees.size();
    for (EntityIndex callee : throwing_callees)
        throw_record_callees.append(callee);
    if (!*failure.what && (body_may_throw || !throwing_callees.empty()) &&
        cc::ast_builder_exceptions_itanium(c) &&
        (x.exceptions.allows == ExceptionSpecification::Allowance::Types ||
         x.exceptions.unexpected_on_violation)) {
        block_node = unexpected_filter(block_node, x.exceptions, body.at);
        if (!block_node)
            return false;
    }
    if (!*failure.what && (body_may_throw || !throwing_callees.empty()) &&
        cc::ast_builder_exceptions_itanium(c) && record(x.type).non_throwing &&
        !x.exceptions.unexpected_on_violation) {
        made.guarded = block_node;
        block_node = terminating_body(block_node, body.at);
        made.wrapper = block_node;
    }
    throw_records.append(made);
    throw_summaries.append(made);
    result_local = 0;
    in_function = false;
    defining_symbol = 0;
    structor_variant = 0;
    structor_class = 0;
    structor_this = 0;
    vtt_parameter = 0;
    if (*failure.what)
        return false;
    /* -g: the function's own line is its body's '{' */
    cc::ast_builder_node_location(
        c, block_node,
        tokens.location(
            node(body.as<SemanticNode::Kind::FunctionBody>().block()).at));
    struct cc::Node &b = cc::ast_builder_ast(c)->nodes[block_node];
    auto count = parameters.size();
    b.a = cc::ast_builder_list(c, parameters.data(), count);
    b.aux = static_cast<uint16_t>(count);
    cc::ast_builder_symbol_body(c, s, block_node);
    cc::ast_builder_symbol_flags_add(c, s, cc::AstSymbolFlagDefined);
    psabi_definition(e, s, body, parameters);
    return direct_function(e, s, body.at, variant);
}

/* the static locals declared in the statement n: defined as the C body's
   declarations would */
void CLowering::define_static_locals(SemanticIndex n)
{
    if (!n || *failure.what || !analysis.semantics.contains(n))
        return;
    using Kind = SemanticNode::Kind;
    const SemanticNode &x = node(n);
    switch (x.kind) {
    case Kind::DeclarationStatement: {
        EntityIndex variable = x.as<Kind::DeclarationStatement>().variable();
        if (analysis.entity_table[variable].kind == Entity::Kind::Variable &&
            !analysis.entity_table[variable].automatic) {
            OwnedArray<uint32_t> discarded;
            declaration_items(x, discarded);
        }
        return;
    }
    case Kind::ExpressionStatement:
    case Kind::ReturnStatement:
        define_static_locals_in(x.children()[0]);
        return;
    case Kind::Block:
    case Kind::Declarations:
    case Kind::TryStatement: {
        uint32_t first = 0, count = 0;
        if (x.kind == Kind::Block) {
            auto block = x.as<Kind::Block>();
            first = block.statements_first();
            count = block.statements_count();
        } else if (x.kind == Kind::Declarations) {
            auto list = x.as<Kind::Declarations>();
            first = list.declarations_first();
            count = list.declarations_count();
        } else {
            auto tried = x.as<Kind::TryStatement>();
            first = tried.handlers_first();
            count = tried.handlers_count();
        }
        NodeList items = analysis.semantics.nodes(first);
        for (uint32_t i = 0; i < count; i++)
            define_static_locals(items[i]);
        if (x.kind == Kind::TryStatement)
            define_static_locals(x.as<Kind::TryStatement>().block());
        return;
    }
    case Kind::Handler:
        define_static_locals(x.as<Kind::Handler>().block());
        return;
    case Kind::IfStatement: {
        auto chosen = x.as<Kind::IfStatement>();
        define_static_locals(chosen.init());
        define_static_locals(chosen.substatement());
        define_static_locals(chosen.otherwise());
        return;
    }
    case Kind::WhileStatement:
        define_static_locals(x.as<Kind::WhileStatement>().substatement());
        return;
    case Kind::DoStatement:
    case Kind::CaseLabel:
    case Kind::DefaultLabel:
    case Kind::IdentifierLabel:
        define_static_locals(x.children()[0]);
        return;
    case Kind::ForStatement: {
        auto loop = x.as<Kind::ForStatement>();
        define_static_locals(loop.init());
        define_static_locals(loop.substatement());
        return;
    }
    case Kind::SwitchStatement: {
        auto selection = x.as<Kind::SwitchStatement>();
        define_static_locals(selection.init());
        define_static_locals(selection.substatement());
        return;
    }
    default:
        return;
    }
}

/* the static locals of the statement expressions in the expression n
   ([ext:gnu_statement_expressions]), through the operators that hold them */
void CLowering::define_static_locals_in(SemanticIndex n)
{
    if (!n || *failure.what || !analysis.semantics.contains(n))
        return;
    using Kind = SemanticNode::Kind;
    const SemanticNode &x = node(n);
    switch (x.kind) {
    case Kind::StatementExpression:
        define_static_locals(
            x.as<SemanticNode::Kind::StatementExpression>().substatement());
        define_static_locals_in(
            x.as<SemanticNode::Kind::StatementExpression>().result());
        return;
    case Kind::Comma:
    case Kind::Binary:
        define_static_locals_in(x.children()[0]);
        define_static_locals_in(x.children()[1]);
        return;
    case Kind::Conversion:
    case Kind::Unary:
        define_static_locals_in(x.children()[0]);
        return;
    default:
        return;
    }
}

bool CLowering::direct_declined(EntityIndex e, const char *why, TokenIndex at)
{
    const cc::Options *o = cc::ast_builder_options(c);
    uint8_t mode = o->vir_aid.cxx_vir;
    if (!mode)
        return true;
    if (complex_arithmetic_unlowered) {
        complex_arithmetic_unlowered = false;
        fail("arithmetic on a complex value outside the direct lowering to "
             "VIR",
             at);
        return false;
    }
    /* (a failure path that did not say why: an internal defect to find) */
    if (!why || !*why)
        why = "internal: the direct builder refused without a reason";
    if (o->vir_aid.report) {
        /* -fvir-report: why the C lowering compiles it */
        OwnedBuffer name;
        spelling(e, name);
        fprintf(stderr, "vir: %.*s: not prebuilt: %s\n",
                static_cast<int>(name.size()), name.data(), why);
    }
    /* -fvir-cxx=only: no silent fallback */
    if (mode == 2) {
        fail(why, at);
        return false;
    }
    return true;
}

uint32_t CLowering::location_of(TokenIndex at)
{
    return this->tokens.location(at);
}

uint32_t CLowering::variable_of(EntityIndex e)
{
    CLowering *l = this;
    if (l->symbols[e])
        return l->symbols[e];
    /* (made here when the C body is not lowered: -g's variables) */
    return l->symbol(e, TokenIndex());
}

codegen::SymbolIndex CLowering::symbol_of(EntityIndex e)
{
    CLowering *l = this;
    return {.index = l->symbol(e, TokenIndex())};
}

codegen::SymbolIndex CLowering::special_symbol_of(EntityIndex e)
{
    CLowering *l = this;
    return {.index = l->special_callee(e, TokenIndex())};
}

bool CLowering::eh_symbols(uint32_t *personality, uint32_t *begin_catch,
                           uint32_t *terminate, uint32_t *end_catch,
                           uint32_t *rethrow)
{
    CLowering *l = this;
    const cc::Options *o = cc::ast_builder_options(l->c);
    /* (the tables are written with the unwind information, for ELF) */
    if ((!o->cfi && !o->ms_eh) || o->target == pp::PpDarwin)
        return false;
    cc::ast_builder_exceptions_ready(l->c, true);
    cc::ast_builder_exception_symbols(l->c, personality, begin_catch,
                                      terminate);
    *end_catch = cc::ast_builder_end_catch_function(l->c);
    if (!l->cxa_rethrow)
        l->runtime_call(l->cxa_rethrow, "__cxa_rethrow", l->void_type);
    *rethrow = l->cxa_rethrow;
    return true;
}

bool CLowering::throw_symbols(Optional<const SemanticNode &> n,
                              codegen::ThrowSymbols *out)
{
    CLowering *l = this;
    cc::AstQualifiedType v = l->pointer_to(l->void_type);
    cc::AstQualifiedType size =
        cc::ast_builder_type_basic(cc::AstTypeUnsignedLong);
    std::array<cc::AstQualifiedType, 3> pointers = {v, v, v};
    uint32_t null = l->cast(cc::ast_builder_integer(l->c, size, 0), v,
                            cc::AstCastIntegerToPointer);
    std::array<uint32_t, 3> nulls = {null, null, null};
    /* (the calls are made for their declarations; the nodes are not used) */
    l->runtime_call(l->cxa_rethrow, "__cxa_rethrow", l->void_type);
    out->rethrow = l->cxa_rethrow;
    if (!n)
        return out->rethrow != 0;
    uint32_t bytes = cc::ast_builder_integer(l->c, size, 0);
    l->runtime_call(l->cxa_allocate_exception, "__cxa_allocate_exception", v,
                    {&size, 1}, {&bytes, 1});
    l->runtime_call(l->cxa_free_exception, "__cxa_free_exception", l->void_type,
                    {pointers.data(), 1}, {nulls.data(), 1});
    l->runtime_call(l->cxa_throw, "__cxa_throw", l->void_type,
                    {pointers.data(), 3}, {nulls.data(), 3});
    out->allocate = l->cxa_allocate_exception;
    out->free = l->cxa_free_exception;
    out->thrown = l->cxa_throw;
    /* [ext:microsoft] __cxa_throw's second argument is the ThrowInfo, which libvccrt's __cxa_throw
       gives to _CxxThrowException */
    if (cc::ast_builder_exceptions_ms(c)) {
        QualifiedType thrown =
            n->as<SemanticNode::Kind::ThrowException>().thrown();
        out->type =
            l->ms_throw_info(thrown, n->at, analysis.size_of_type(thrown));
    } else
        out->type = l->typeinfo(
            n->as<SemanticNode::Kind::ThrowException>().thrown().unqualified(),
            n->at);
    QualifiedType element;
    EntityIndex destructor = l->element_destructor(
        n->as<SemanticNode::Kind::ThrowException>().thrown(), element);
    if (destructor) {
        out->destructor = l->special_callee(destructor, n->at);
        if (!out->destructor)
            return false;
        cc::ast_builder_symbol_flags_add(l->c, out->destructor,
                                         cc::AstSymbolFlagAddressTaken);
    }
    return out->type != 0;
}

codegen::SymbolIndex CLowering::typeinfo_symbol(TypeIndex t, TokenIndex at)
{
    return {.index = this->exception_type_object(t, at)};
}

codegen::SymbolIndex CLowering::cpu_symbol(const char *name, uint32_t words)
{
    CLowering *l = this;
    for (const CpuSymbol &x : l->cpu_symbols)
        if (!strcmp(x.name, name))
            return {.index = x.symbol};
    cc::AstQualifiedType t = cc::ast_builder_type_function(l->c, l->void_type);
    int kind = cc::AstSymbolFunction;
    if (words) {
        kind = cc::AstSymbolVariable;
        t = cc::ast_builder_type_array(
            l->c, cc::ast_builder_type_basic(cc::AstTypeUnsignedInt), words,
            true);
    }
    uint32_t s =
        cc::ast_builder_symbol(l->c, kind, name, strlen(name), t,
                               cc::AstStorageNone, cc::AstSymbolFlagGlobal, 0);
    cc::ast_builder_toplevel(l->c, s);
    cc::ast_builder_symbol_flags_add(l->c, s, cc::AstSymbolFlagUsed);
    l->cpu_symbols.append({.name = name, .symbol = s});
    return {.index = s};
}

uint32_t CLowering::label_reference(uint32_t identifier)
{
    CLowering *l = this;
    return cc::ast_builder_label_reference(l->c, l->label(identifier));
}

uint32_t CLowering::label_address(uint32_t identifier)
{
    CLowering *l = this;
    return cc::ast_builder_label_address_taken(l->c, l->label(identifier));
}

bool CLowering::asm_statement(const SemanticNode &n, uint32_t *index)
{
    CLowering *l = this;
    for (size_t i = l->asm_records.size(); i-- > 0;)
        if (l->asm_records[i].node == n) {
            *index = l->asm_records[i].index;
            return true;
        }
    /* an always_inline callee's: its record apart from the operands */
    if ((n.as<SemanticNode::Kind::GnuAsmStatement>().flags() >> 8) &&
        !cc::ast_builder_options(l->c)->vir_aid.cxx_skip_body)
        return false;
    if (!l->asm_statement(n, true))
        return false;
    *index = l->asm_records.back().index;
    return true;
}

bool CLowering::filter_symbols(EntityIndex e, uint32_t *types, uint32_t room,
                               uint32_t *count, uint32_t *unexpected)
{
    CLowering *l = this;
    const Entity &x = l->analysis.entity_table[e];
    TokenIndex at = l->node(x.definition).at;
    if (x.exceptions.type_count > room)
        return false;
    for (uint32_t i = 0; i < x.exceptions.type_count; i++) {
        types[i] = l->filter_type(x.exceptions, i, at);
        if (!types[i])
            return false;
    }
    *count = x.exceptions.type_count;
    if (!l->call_unexpected_function) {
        /* (made for its declaration; the node is not used) */
        cc::AstQualifiedType v = l->pointer_to(l->void_type);
        uint32_t null = l->cast(
            cc::ast_builder_integer(
                l->c, cc::ast_builder_type_basic(cc::AstTypeUnsignedLong), 0),
            v, cc::AstCastIntegerToPointer);
        l->runtime_call(l->call_unexpected_function, "__cxa_call_unexpected",
                        l->void_type, {&v, 1}, {&null, 1});
    }
    *unexpected = l->call_unexpected_function;
    return *unexpected != 0;
}

bool CLowering::instrument_symbols(uint32_t *enter, uint32_t *exit)
{
    CLowering *l = this;
    cc::AstQualifiedType v = l->pointer_to(l->void_type);
    std::array<cc::AstQualifiedType, 2> parameters = {v, v};
    std::array<uint32_t, 2> arguments = {};
    for (uint32_t &x : arguments)
        x = l->cast(
            cc::ast_builder_integer(
                l->c, cc::ast_builder_type_basic(cc::AstTypeUnsignedLong), 0),
            v, cc::AstCastIntegerToPointer);
    /* (made for their declarations of the symbols; the nodes are not
       used) */
    l->runtime_call(l->enter_hook, "__cyg_profile_func_enter", l->void_type,
                    {parameters.data(), 2}, {arguments.data(), 2});
    l->runtime_call(l->exit_hook, "__cyg_profile_func_exit", l->void_type,
                    {parameters.data(), 2}, {arguments.data(), 2});
    *enter = l->enter_hook;
    *exit = l->exit_hook;
    return *enter && *exit;
}

void CLowering::static_temporaries_of(EntityIndex e, codegen::StaticGuard *out)
{
    guard_temporaries.clear();
    for (const StaticStorage &made : static_storage) {
        if (made.owner != e)
            continue;
        if (!made.temporary)
            out->array_destroyer = made.destroyer;
        else
            guard_temporaries.append(
                {.symbol = made.temporary, .destroyer = made.destroyer});
    }
    out->temporaries = {guard_temporaries.data(), guard_temporaries.size()};
    out->temporary_per_thread = analysis.entity_table[e].c11_thread_local;
    out->temporary_model = thread_model(true);
}

bool CLowering::global_guard(EntityIndex e, codegen::StaticGuard *out)
{
    CLowering *l = this;
    if (l->direct_only())
        l->declare_atexit(l->analysis.entity_table[e].c11_thread_local);
    uint32_t registered = l->cxa_atexit;
    if (l->analysis.entity_table[e].c11_thread_local)
        registered = l->cxa_thread_atexit;
    *out = {.atexit = registered, .dso_handle = l->dso_handle};
    l->static_temporaries_of(e, out);
    return true;
}

bool CLowering::direct_calls(uint32_t s, const OwnedArray<uint32_t> &statements)
{
    return direct_thread_calls(s, 0, statements);
}

bool CLowering::direct_thread_calls(uint32_t s, uint32_t guard,
                                    const OwnedArray<uint32_t> &statements)
{
    if (!cc::ast_builder_options(c)->vir_aid.cxx_vir)
        return true;
    OwnedArray<uint32_t> callees;
    for (uint32_t statement_node : statements) {
        /* (call_void's: a statement of a call of a function's name) */
        callees.append(called_by(statement_node));
    }
    return direct_function(EntityIndex(), s, TokenIndex(), 0,
                           {.kind = codegen::Synthesis::Kind::Calls,
                            .calls = {callees.data(), callees.size()},
                            .guard = guard,
                            .model = thread_model(true)});
}

bool CLowering::direct_destroy_array(uint32_t s, uint32_t object,
                                     QualifiedType type, TokenIndex at,
                                     bool per_thread)
{
    if (!cc::ast_builder_options(c)->vir_aid.cxx_vir)
        return true;
    QualifiedType element;
    EntityIndex destructor = element_destructor(type, element);
    return direct_function(EntityIndex(), s, at, 0,
                           {.kind = codegen::Synthesis::Kind::DestroyArray,
                            .destructor = destructor,
                            .size = analysis.size_of_type(element),
                            .object = object,
                            .count = element_count(type, element),
                            .model = thread_model(true),
                            .per_thread = per_thread});
}

/* as the walker (codegen/walk/expression.cpp): the default for the
   output, or -ftls-model= if stronger; as ThreadAccess::model */
int CLowering::thread_model(bool local) const
{
    const cc::Options *o = cc::ast_builder_options(c);
    int model = cc::CcTlsInitialExec;
    if (local)
        model = cc::CcTlsLocalExec;
    if (o->pic == 2)
        model = cc::CcTlsGlobalDynamic;
    model = std::max(o->tlsmodel, model);
    if (model == cc::CcTlsLocalExec)
        return 0;
    if (model == cc::CcTlsInitialExec)
        return 1;
    return 2;
}

codegen::SymbolIndex CLowering::memset_symbol()
{
    CLowering *l = this;
    cc::AstQualifiedType v = l->pointer_to(l->void_type);
    cc::AstQualifiedType size =
        cc::ast_builder_type_basic(cc::AstTypeUnsignedLong);
    std::array<cc::AstQualifiedType, 3> parameters = {
        v, cc::ast_builder_type_basic(cc::AstTypeInt), size};
    std::array<uint32_t, 3> arguments = {
        l->cast(cc::ast_builder_integer(l->c, size, 0), v,
                cc::AstCastIntegerToPointer),
        cc::ast_builder_integer(l->c, parameters[1], 0),
        cc::ast_builder_integer(l->c, size, 0)};
    /* (made for its declaration of the symbol; the node is not used) */
    l->runtime_call(l->memset_function, "memset", v, {parameters.data(), 3},
                    {arguments.data(), 3});
    return {.index = l->memset_function};
}

codegen::SymbolIndex CLowering::nan_symbol(bool single)
{
    CLowering *l = this;
    cc::AstQualifiedType text =
        l->pointer_to(cc::ast_builder_type_basic(cc::AstTypeUnsignedChar));
    cc::AstQualifiedType size =
        cc::ast_builder_type_basic(cc::AstTypeUnsignedLong);
    uint32_t argument = l->cast(cc::ast_builder_integer(l->c, size, 0), text,
                                cc::AstCastIntegerToPointer);
    uint32_t *slot = &l->nan_function;
    const char *name = "nan";
    int result = cc::AstTypeDouble;
    if (single) {
        slot = &l->nanf_function;
        name = "nanf";
        result = cc::AstTypeFloat;
    }
    /* (made for its declaration of the symbol; the node is not used) */
    l->runtime_call(*slot, name, cc::ast_builder_type_basic(result), {&text, 1},
                    {&argument, 1});
    return {.index = *slot};
}

bool CLowering::machine_asm(const char *text, uint32_t outputs, bool input,
                            uint32_t *index)
{
    CLowering *l = this;
    static const auto fixed =
        std::to_array<const char *const>({"=a", "=d", "=c"});
    cc::AstQualifiedType word = cc::ast_builder_type_basic(cc::AstTypeLong);
    std::array<cc::AstBuilderAsmOperand, 4> operands = {};
    uint32_t count = 0;
    for (; count < outputs && count < fixed.size(); count++) {
        operands[count].constraint = {.text = fixed[count], .length = 2};
        operands[count].expr = c_variable(l->c, c_local(l->c, word), word);
    }
    if (input) {
        operands[count].constraint = {.text = "r", .length = 1};
        operands[count].expr = c_variable(l->c, c_local(l->c, word), word);
        count++;
    }
    uint32_t made =
        cc::ast_builder_asm(l->c, {.text = text, .length = strlen(text)}, true,
                            false, true, operands.data(), outputs, count);
    *index = cc::ast_builder_ast(l->c)->nodes[made].a;
    return true;
}

bool CLowering::thread_pointer_asm(uint32_t *index)
{
    CLowering *l = this;
    const char *tmpl = "";
    auto target = cc::ast_builder_options(l->c)->target;
    if (target == pp::PpLinuxX8664)
        tmpl = "movq %%fs:0, %0";
    else if (target == pp::PpLinuxAarch64)
        tmpl = "mrs %0, TPIDR_EL0";
    if (!*tmpl)
        return false;
    cc::AstQualifiedType v = l->pointer_to(l->void_type);
    uint32_t result = c_local(l->c, v);
    cc::AstBuilderAsmOperand output;
    output.constraint = {.text = "=r", .length = 2};
    output.expr = c_variable(l->c, result, v);
    uint32_t made =
        cc::ast_builder_asm(l->c, {.text = tmpl, .length = strlen(tmpl)}, false,
                            false, true, &output, 1, 1);
    *index = cc::ast_builder_ast(l->c)->nodes[made].a;
    return true;
}

uint32_t CLowering::noop_coroutine_function()
{
    if (!noop_coro_symbol) {
        static constexpr const char *name = "__NoopCoro_ResumeDestroy";
        noop_coro_symbol = local_function(name, strlen(name));
        cc::ast_builder_symbol_body(c, noop_coro_symbol,
                                    make(cc::AstNodeBlock, 0, 0, 0, 0, 0, 0));
        cc::ast_builder_symbol_flags_add(c, noop_coro_symbol,
                                         cc::AstSymbolFlagDefined);
    }
    return noop_coro_symbol;
}

bool CLowering::noop_coroutine(uint32_t *frame, uint32_t *function)
{
    CLowering *l = this;
    *function = l->noop_coroutine_function();
    cc::ast_builder_symbol_flags_add(l->c, *function, cc::AstSymbolFlagUsed);
    if (!l->noop_frame) {
        static constexpr const char *name = ".L__NoopCoro_Frame";
        cc::AstQualifiedType t = cc::ast_builder_type_array(
            l->c, l->pointer_to(l->void_type), 2, true);
        l->noop_frame =
            cc::ast_builder_symbol(l->c, cc::AstSymbolVariable, name,
                                   strlen(name), t, cc::AstStorageStatic, 0, 0);
        cc::ast_builder_toplevel(l->c, l->noop_frame);
        /* (both slots from the start: threads taking the handle write
           nothing) */
        OwnedArray<CLowering::TableEntry> entries;
        entries.resize(2);
        for (CLowering::TableEntry &entry : entries)
            entry = {.symbol = *function};
        l->define_table(l->noop_frame, entries);
        cc::ast_builder_symbol_flags_add(l->c, l->noop_frame,
                                         cc::AstSymbolFlagUsed);
    }
    *frame = l->noop_frame;
    return true;
}

/* [ext:clang_builtin_functions] __builtin_coro_noop() is the address of a
   frame whose resume and destroy slots hold the no-op function, as the
   direct builder's: either may resume or destroy the other's handle */
uint32_t CLowering::noop_coroutine_handle(cc::AstQualifiedType result)
{
    uint32_t frame = 0, function = 0;
    noop_coroutine(&frame, &function);
    cc::AstQualifiedType slot = pointer_to(void_type);
    cc::AstQualifiedType array = cc::ast_builder_type_array(c, slot, 2, true);
    return cast(address_of(c_variable(c, frame, array), pointer_to(slot)),
                result, cc::AstCastPointerToPointer);
}

bool CLowering::object_size(const SemanticNode &n, uint64_t *size)
{
    CLowering *l = this;
    for (size_t i = l->object_sizes.size(); i-- > 0;)
        if (l->object_sizes[i].node == n)
            return cc::ast_builder_integer_value(l->c, l->object_sizes[i].made,
                                                 size);
    return false;
}

namespace
{

/* what a builtin is given: a call's arguments or a shuffle's lanes */
struct BuiltinOperands {
    uint32_t first, count;
};

BuiltinOperands builtin_operands(const SemanticNode &n)
{
    if (n.kind == SemanticNode::Kind::VectorShuffle) {
        auto shuffle = n.as<SemanticNode::Kind::VectorShuffle>();
        return {.first = shuffle.lanes_first(), .count = shuffle.lanes_count()};
    }
    auto call = n.as<SemanticNode::Kind::Call>();
    return {.first = call.arguments_first(), .count = call.arguments_count()};
}

} // namespace

bool CLowering::stencil(const SemanticNode &n, EntityIndex e,
                        codegen::Stencil *out)
{
    CLowering *l = this;
    const BuiltinOperands operands = builtin_operands(n);
    const Entity &f = l->analysis.entity_table[e];
    if (!f.name || operands.count > 32)
        return false;
    size_t length = 0;
    const char *name = l->tokens.pp.identifier_spelling(f.name - 1, &length);
    if (!memmem(name, length, "_ia32_", 6))
        return false;
    NodeList items = l->analysis.semantics.nodes(operands.first);
    OwnedArray<uint32_t> arguments;
    for (uint32_t i = 0; i < operands.count; i++) {
        /* a constant is itself; another stands for the value by its type */
        const SemanticNode &x = l->node(items[i]);
        cc::AstQualifiedType t = l->type(x.type, n.at);
        if (x.evaluation == Constness::Constant &&
            l->record(x.type).kind == Type::Kind::Fundamental)
            arguments.append(cc::ast_builder_integer(
                l->c, t, static_cast<int64_t>(x.value)));
        else
            arguments.append(c_variable(l->c, c_local(l->c, t), t));
    }
    cc::AstQualifiedType result =
        ast_unqualified_type(l->type(l->record(f.type).operand, n.at));
    out->record = cc::ast_builder_builtin_call(
        l->c, name, length, result, arguments.data(), operands.count);
    if (*l->failure.what || !out->record)
        return false;
    out->op = ::codegen::x64_operator_of(l->c, out->record, l->direct_built);
    return ::codegen::x64_stencil_operands(l->c, out->record, &out->in_block);
}

bool CLowering::generic_stencil(const SemanticNode &n, codegen::Stencil *out)
{
    CLowering *l = this;
    const BuiltinOperands operands = builtin_operands(n);
    /* (x86-64's lane bodies and stencils: other targets build the builtin
       themselves, and x86_generic_build reports an error there) */
    if (cc::ast_builder_options(l->c)->target != pp::PpLinuxX8664 ||
        operands.count > 3 || n.op < 15)
        return false;
    NodeList items = l->analysis.semantics.nodes(operands.first);
    std::array<uint32_t, 3> arguments = {0, 0, 0};
    for (uint32_t i = 0; i < operands.count; i++) {
        /* (a value stands for itself by its type) */
        cc::AstQualifiedType t = l->type(l->node(items[i]).type, n.at);
        arguments[i] = c_variable(l->c, c_local(l->c, t), t);
    }
    out->record = cc::ast_builder_x86_generic(
        l->c, SemanticAnalysis::x86_generic_builtin(n.op), arguments.data(),
        operands.count);
    if (*l->failure.what || !out->record)
        return false;
    out->op = ::codegen::x64_operator_of(l->c, out->record, l->direct_built);
    return ::codegen::x64_stencil_operands(l->c, out->record, &out->in_block);
}

bool CLowering::thread_access(EntityIndex e, codegen::ThreadAccess *out)
{
    CLowering *l = this;
    if (l->needs_thread_wrapper(e)) {
        size_t i = l->thread_entry(e, TokenIndex());
        if (i == SIZE_MAX)
            return false;
        out->wrapper = l->thread_variables[i].wrapper;
        cc::ast_builder_symbol_flags_add(l->c, out->wrapper,
                                         cc::AstSymbolFlagUsed);
        return true;
    }
    out->symbol = l->symbol(e, TokenIndex());
    if (!out->symbol)
        return false;
    const Entity &x = l->analysis.entity_table[e];
    out->model = l->thread_model(x.defined || x.linkage_of_name ==
                                                  Entity::Linkage::Internal);
    return true;
}

/* the next object of static storage of owner's initialization, made when
   the direct builder asks for it: _ZGR<owner>_<n>, and for an array with
   destructors the function that destroys its elements */
bool CLowering::static_temporary(EntityIndex owner, SemanticIndex n,
                                 bool backing, uint32_t taken,
                                 codegen::StaticTemporary *out)
{
    CLowering *l = this;
    const SemanticNode &x = l->node(n);
    EntityIndex outer_owner = l->static_owner;
    uint32_t outer_count = l->static_temporaries;
    l->static_owner = owner;
    l->static_temporaries = taken;
    cc::AstQualifiedType t = l->type(x.type, x.at);
    QualifiedType element;
    bool destroyed = false;
    if (backing) {
        const struct Type &array = l->record(x.type);
        t = cc::ast_builder_type_array(
            l->c, ast_unqualified_type(l->type(array.operand, x.at)),
            array.bound, true);
        if (l->element_destructor(x.type, element))
            destroyed = true;
    }
    uint32_t s = l->reference_temporary_symbol(t, x.at);
    l->static_owner = outer_owner;
    l->static_temporaries = outer_count;
    if (!s)
        return false;
    uint32_t destroyer = 0;
    if (destroyed) {
        destroyer = l->generated_function("__cxx_global_array_dtor");
        OwnedArray<uint32_t> none;
        cc::ast_builder_symbol_body(l->c, destroyer, l->block(none));
        cc::ast_builder_symbol_flags_add(l->c, destroyer,
                                         cc::AstSymbolFlagDefined);
        l->pending_destroyers.append(
            {.function = destroyer,
             .object = s,
             .type = x.type,
             .at = x.at,
             .per_thread = l->analysis.entity_table[owner].c11_thread_local});
    }
    *out = {.symbol = s, .destroyer = destroyer};
    return true;
}

bool CLowering::static_guard(EntityIndex e, codegen::StaticGuard *out)
{
    CLowering *l = this;
    for (size_t i = 0; i < l->guarded_entities.size(); i++)
        if (l->guarded_entities[i] == e) {
            if (l->direct_only())
                l->declare_atexit(l->analysis.entity_table[e].c11_thread_local);
            uint32_t registered = l->cxa_atexit;
            if (l->analysis.entity_table[e].c11_thread_local)
                registered = l->cxa_thread_atexit;
            *out = {.guard = l->guards[i],
                    .acquire = l->guard_acquire,
                    .release = l->guard_release,
                    .abort = l->guard_abort,
                    .atexit = registered,
                    .dso_handle = l->dso_handle};
            l->static_temporaries_of(e, out);
            return true;
        }
    /* (a declaration the lowering did not reach) */
    if (!l->guarded_static_symbols(e))
        return false;
    return static_guard(e, out);
}

bool CLowering::dynamic_cast_symbols(TypeIndex source, TypeIndex target,
                                     uint32_t *source_info,
                                     uint32_t *target_info, uint32_t *function,
                                     uint32_t *bad_cast)
{
    CLowering *l = this;
    *source_info = l->typeinfo(source, TokenIndex());
    *target_info = l->typeinfo(target, TokenIndex());
    if (!*source_info || !*target_info)
        return false;
    cc::ast_builder_symbol_flags_add(l->c, *source_info, cc::AstSymbolFlagUsed);
    cc::ast_builder_symbol_flags_add(l->c, *target_info, cc::AstSymbolFlagUsed);
    cc::AstQualifiedType vp = l->pointer_to(l->void_type);
    cc::AstQualifiedType ptrdiff = cc::ast_builder_type_basic(cc::AstTypeLong);
    std::array<cc::AstQualifiedType, 4> parameters = {vp, vp, vp, ptrdiff};
    std::array<uint32_t, 4> arguments = {};
    for (uint32_t i = 0; i < 3; i++)
        arguments[i] = l->cast(cc::ast_builder_integer(l->c, ptrdiff, 0), vp,
                               cc::AstCastIntegerToPointer);
    arguments[3] = cc::ast_builder_integer(l->c, ptrdiff, 0);
    /* (made for its declaration of the symbol; the node is not used) */
    l->runtime_call(l->cxa_dynamic_cast, "__dynamic_cast", vp,
                    {parameters.data(), 4}, {arguments.data(), 4});
    *function = l->cxa_dynamic_cast;
    /* [expr.dynamic.cast]/9 (made for its declaration too) */
    l->runtime_call(l->cxa_bad_cast, "__cxa_bad_cast", l->void_type);
    *bad_cast = l->cxa_bad_cast;
    return *function != 0 && *bad_cast != 0;
}

uint32_t CLowering::string_of(SemanticIndex node)
{
    CLowering *l = this;
    const SemanticNode &n = l->node(node);
    StringLiteralData data;
    if (n.kind == SemanticNode::Kind::PredefinedName)
        predefined_name_data(l->analysis, n, data);
    else
        string_literal_data(l->analysis, n, data);
    /* the code generator's reference of kind 1, a string
       (CodegenReferenceString, codegen-internal.h) */
    return (1U << 28) | cc::ast_builder_string_data(l->c, data.bytes.data(),
                                                    data.count, data.size,
                                                    data.kind);
}

bool CLowering::source_location(const SemanticNode &n, TokenIndex at,
                                EntityIndex function,
                                codegen::SourceLocationValue *out)
{
    CLowering *l = this;
    TokenIndex outer_at = l->call_site_at;
    EntityIndex outer_function = l->call_site_function;
    l->call_site_at = at;
    l->call_site_function = function;
    l->location_reference = 0;
    uint32_t made = l->SourceLocation(n);
    l->call_site_at = outer_at;
    l->call_site_function = outer_function;
    if (!made)
        return false;
    auto which = static_cast<SourceLocationBuiltin>(n.op);
    if (which == SourceLocationBuiltin::Line ||
        which == SourceLocationBuiltin::Column) {
        TokenIndex where = n.at;
        if (at)
            where = at;
        SourcePosition p = l->tokens.position(where);
        out->number = p.line;
        if (which == SourceLocationBuiltin::Column)
            out->number = p.column;
        return true;
    }
    out->reference = l->location_reference;
    return out->reference != 0;
}

bool CLowering::integer_value(SemanticIndex node, uint64_t *value)
{
    CLowering *l = this;
    /* [expr.const]: the node's value as the analysis evaluates it (not
       manifestly constant-evaluated: std::is_constant_evaluated() is
       false), where it is no constant expression nothing folds */
    return l->evaluator.integer_constant(node, *value);
}

codegen::SymbolIndex CLowering::base_symbol_of(EntityIndex e)
{
    CLowering *l = this;
    uint32_t s = l->symbol(e, TokenIndex(), 2);
    if (s)
        cc::ast_builder_symbol_flags_add(l->c, s, cc::AstSymbolFlagUsed);
    return {.index = s};
}

codegen::SymbolIndex CLowering::vtt_symbol_of(EntityIndex k)
{
    return {.index = this->vtt(k, TokenIndex())};
}

bool CLowering::sub_vtt(EntityIndex k, EntityIndex b, uint32_t *index)
{
    return this->base_sub_vtt(k, b, *index);
}

uint32_t CLowering::vtt_group(EntityIndex k, uint32_t group)
{
    return this->vtt_group_index(k, group);
}

codegen::SymbolIndex CLowering::address_point(EntityIndex k, uint32_t group,
                                              int64_t *offset)
{
    CLowering *l = this;
    uint32_t s = l->vtable(k, TokenIndex());
    if (!s)
        return {};
    TableSpec t;
    t.k = k;
    t.layout = k;
    TableShape sh;
    l->vtable_layout.table_shape(t, sh);
    cc::ast_builder_symbol_flags_add(l->c, s, cc::AstSymbolFlagUsed);
    *offset = static_cast<int64_t>(sh.points[group]) * 8;
    return {.index = s};
}

bool CLowering::direct_function(EntityIndex e, uint32_t s, TokenIndex at,
                                int variant, const codegen::Synthesis &made)
{
    /* (the marker belongs to the body being lowered: a function built while
       that body is still lowered, a destroyer, neither sees nor clears it;
       the body's own build keeps it for direct_declined, and clears it
       when it is done) */
    bool nested = in_function;
    bool enclosing_marker = complex_arithmetic_unlowered;
    if (nested)
        complex_arithmetic_unlowered = false;
    bool built = direct_function_built(e, s, at, variant, made);
    complex_arithmetic_unlowered = false;
    while (!pending_destroyers.empty()) {
        PendingDestroyer d = pending_destroyers.back();
        pending_destroyers.resize(pending_destroyers.size() - 1);
        if (!direct_destroy_array(d.function, d.object, d.type, d.at,
                                  d.per_thread))
            built = false;
    }
    if (nested)
        complex_arithmetic_unlowered = enclosing_marker;
    return built;
}

bool CLowering::direct_function_built(EntityIndex e, uint32_t s, TokenIndex at,
                                      int variant,
                                      const codegen::Synthesis &made)
{
    const cc::Options *o = cc::ast_builder_options(c);
    uint8_t mode = o->vir_aid.cxx_vir;
    if (!mode)
        return true;
    /* (what the walker does around a body the builder does not yet: Windows
       x64's prologues) */
    vir::Target target = vir::Target::A64Linux;
    /* (Windows x64: the Microsoft convention on x86-64's instructions;
       exceptions: cleanups only, by __vccxx_handler's tables, EW2) */
    if (o->target == pp::PpLinuxX8664 || o->target == pp::PpWin64)
        target = vir::Target::X8664linux;
    else if (o->target == pp::PpDarwin)
        target = vir::Target::A64Darwin;
    else if (o->target != pp::PpLinuxAarch64)
        return direct_declined(
            e, "a target other than arm64, x86-64 and Windows x64, Apple arm64",
            at);
    ::codegen::gen::NamedBlocks named_blocks;
    codegen::FunctionRequest request{.analysis = analysis,
                                     .behavior = tokens.files.behavior,
                                     .named_blocks = named_blocks,
                                     .unit = *this};
    request.function = e;
    request.symbol = s;
    request.keep_variables = !o->opt;
    request.has_variables = o->debug != 0;
    const Entity &x = analysis.entity_table[e];
    /* (a nodebug function has no line rows of its own, so an inlined copy
       is at its caller's line) */
    if (o->debug && !(x.gnu_flags & GnuFlag::Nodebug)) {
        request.has_locations = true;
    }
    direct_built = s;
    request.variant = variant;
    request.synthesis = made;
    request.target = target;
    request.windows = o->target == pp::PpWin64;
    request.popcount = cc::ast_builder_has_popcount(c, s);
    request.vector_bytes = cc::ast_builder_vector_bytes(c, s);
    request.integer_vector_bytes = cc::ast_builder_integer_vector_bytes(c, s);
    request.exceptions = cc::ast_builder_exceptions_enabled(c);
    request.wrapv = o->wrapv != 0;
    request.auto_zero = o->autozero != 0;
    request.instruments = o->instrument != 0;
    request.builtin_functions = !o->no_builtin;
    std::array<uint64_t, cc::CcDisabledBuiltinWords> memcpy_bit = {};
    cc::builtin_disable(memcpy_bit.data(), "memcpy");
    request.builtin_memcpy = request.builtin_functions;
    for (size_t i = 0; i < memcpy_bit.size(); i++)
        if (memcpy_bit[i] & o->disabled_builtins[i])
            request.builtin_memcpy = false;
    request.static_temporaries = direct_only();
    request.global_guard = made.kind == codegen::Synthesis::Kind::Initialize;
    if (e) {
        /* [basic.start.main]/1: main in the global namespace */
        OwnedBuffer name;
        spelling(e, name);
        EntityIndex around = analysis.entity_table[e].enclosing;
        request.is_main = name.size() == 4 && !memcmp(name.data(), "main", 4) &&
                          (!around || !analysis.entity_table[around].enclosing);
    }
    vir::Function f;
    const char *why = "";
    if (codegen::build_function(request, &f, &why)) {
        cc::ast_builder_prebuilt_functions(c, target)->add(s, &f, named_blocks);
        return true;
    }
    return direct_declined(e, why, at);
}

bool CLowering::function_definition_or_drop(EntityIndex e)
{
    switch (definition_policy(analysis, e)) {
    case DefinitionPolicy::None:
        return true;
    case DefinitionPolicy::Always:
        return function_definition(e);
    case DefinitionPolicy::WhenUsed:
        break;
    }
    /* (a use lowered before this definition: its symbol is called) */
    bool used = worklist.used(e);
    if (!used && !lowering_waiting && definition_waits_for_use(analysis, e)) {
        worklist.wait(e);
        return true;
    }
    if (function_definition(e))
        return true;
    if (!*failure.what || used)
        return false;
    DroppedFunction d;
    d.entity = e;
    d.failure = failure;
    dropped_functions.append(d);
    failure = LoweringFailure();
    complex_arithmetic_unlowered = false;
    in_function = false;
    defining_symbol = 0;
    return true;
}

bool CLowering::function_definition(EntityIndex e)
{
    const Entity &x = analysis.entity_table[e];
    const SemanticNode &body = node(x.definition);
    /* [ext.clang] a function in several target_version versions: its
       resolver (an ifunc) and the versions' symbols are not made */
    for (EntityIndex f : analysis.multiversioned_functions)
        if (f == e)
            return fail("a function in several target_version versions",
                        body.at);
    if (with_virtual_bases(e)) {
        /* [abi:mangling-special-ctor-dtor]: the base object variant (the
           VTT after this, no virtual base), then the complete object one,
           each from the body; the second lowering makes its own symbols
           of the automatic variables */
        uint32_t base = symbol(e, body.at, 2);
        if (!base)
            return false;
        OwnedArray<EntityIndex> before;
        for (EntityIndex i; i.index() < symbols.size(); i++)
            if (!symbols[i])
                before.append(i);
        if (!definition_body(e, base, 2))
            return false;
        for (EntityIndex i : before)
            if (analysis.entity_table[i].kind == Entity::Kind::Variable &&
                analysis.entity_table[i].automatic)
                symbols[i] = 0;
        /* ([temp.explicit]/10: an explicit instantiation definition's
           is emitted whether used or not) */
        if (x.inline_ && !complete_symbols[e] &&
            analysis.explicitly_instantiated(e) !=
                EntityDetails::InstantiationKind::Definition) {
            /* [abi:vague-inline]: made where called (complete_variants) */
            worklist.queue_variant(e);
        } else if (!complete_variant(e)) {
            return false;
        }
        if (x.virtual_ && !thunk_definitions(e, body.at))
            return false;
        return !(x.virtual_ && x.special == Entity::SpecialMember::Destructor &&
                 !deleting_destructor(e, body.at, true));
    }
    uint32_t s = symbol(e, body.at);
    if (!s || !definition_body(e, s, 0))
        return false;
    const struct Type &f = record(x.type);
    CheckedSpan<const QualifiedType> types =
        analysis.type_table.parameters(x.type.unqualified());
    if (x.virtual_ && !thunk_definitions(e, body.at))
        return false;
    if (x.virtual_ && x.special == Entity::SpecialMember::Destructor &&
        !deleting_destructor(e, body.at, true))
        return false;
    /* (an explicit instantiation's is called from other units, as one not
       inline) */
    if (x.special == Entity::SpecialMember::None ||
        (x.inline_ && analysis.explicitly_instantiated(e) !=
                          EntityDetails::InstantiationKind::Definition))
        return true;
    /* [abi:mangling-special-ctor-dtor]: the complete object variant, which
       for a class without virtual bases does what the base object one does
       (clang makes it an alias): a call of it */
    uint32_t complete = symbol(e, body.at, 1);
    if (!complete)
        return false;
    /* (internal linkage: the base object variant is the complete one too,
       symbol) */
    if (complete == s)
        return true;
    /* [impl.clang] (-mconstructor-aliases, every ELF target): the complete
       object variant is an alias of the base object one; when weak
       (an explicit instantiation definition), both are in one COMDAT
       group named by the C5/D5 variant */
    if (target_id != pp::PpDarwin && target_id != pp::PpWin64) {
        OwnedBuffer base_name, group_name, why;
        if (itanium_symbol_name(analysis, tokens.pp, e, base_name.get(), 2,
                                why.get()) &&
            itanium_symbol_name(analysis, tokens.pp, e, group_name.get(), 5,
                                why.get())) {
            cc::ast_builder_symbol_alias(c, complete, base_name.data(),
                                         base_name.size());
            if (analysis.explicitly_instantiated(e) ==
                EntityDetails::InstantiationKind::Definition)
                cc::ast_builder_symbol_comdat(c, s, group_name.data(),
                                              group_name.size());
            cc::ast_builder_symbol_flags_add(c, s, cc::AstSymbolFlagUsed);
            return true;
        }
    }
    OwnedArray<uint32_t> forwarded, arguments;
    OwnedArray<cc::AstQualifiedType> parameter_types;
    parameter_types.append(
        pointer_to(type(analysis.entity_table[x.enclosing].type, body.at)));
    for (uint32_t i = 0; i < f.parameter_count; i++)
        parameter_types.append(parameter_type(types[i], body.at));
    for (uint32_t i = 0;
         i < body.as<SemanticNode::Kind::FunctionBody>().parameters_count();
         i++) {
        cc::AstQualifiedType t = parameter_types[i];
        uint32_t p = c_local(c, t);
        cc::ast_builder_symbol_flags_add(c, p, cc::AstSymbolFlagParameter);
        forwarded.append(p);
        arguments.append(c_variable(c, p, t));
    }
    cc::AstQualifiedType function = entity_type(e, body.at);
    uint32_t callee = cast(make(cc::AstNodeVariable, function, s, 0, 0, 0, 0),
                           pointer_to(function), cc::AstCastFunctionDecay);
    cc::ast_builder_symbol_flags_add(c, s, cc::AstSymbolFlagUsed);
    uint32_t call = make(
        cc::AstNodeCall, void_type, callee,
        cc::ast_builder_list(
            c, arguments.data(),
            body.as<SemanticNode::Kind::FunctionBody>().parameters_count()),
        body.as<SemanticNode::Kind::FunctionBody>().parameters_count(), 0, 0);
    uint32_t statement_node = c_statement(c, call);
    uint32_t thunk = block(&statement_node, 1);
    struct cc::Node &t = cc::ast_builder_ast(c)->nodes[thunk];
    t.a = cc::ast_builder_list(
        c, forwarded.data(),
        body.as<SemanticNode::Kind::FunctionBody>().parameters_count());
    t.aux = static_cast<uint16_t>(
        body.as<SemanticNode::Kind::FunctionBody>().parameters_count());
    cc::ast_builder_symbol_body(c, complete, thunk);
    cc::ast_builder_symbol_flags_add(c, complete, cc::AstSymbolFlagDefined);
    /* Apple's returns this, which the forwarding above does not: built from
       the same body, as clang does without constructor aliases */
    if (target_id == pp::PpDarwin)
        return direct_function(e, complete, body.at, 0);
    return true;
}

/* a value of a 128-bit integer type t: ((unsigned __int128)high << 64) |
   low, converted to t, which C folds */
uint32_t CLowering::wide_integer(QualifiedType t, common::UInt128 v)
{
    cc::AstQualifiedType u = cc::ast_builder_type_basic(cc::AstTypeUint128);
    cc::AstQualifiedType ull =
        cc::ast_builder_type_basic(cc::AstTypeUnsignedLongLong);
    uint32_t high =
        cast(cc::ast_builder_integer(c, ull, static_cast<int64_t>(v >> 64)), u,
             cc::AstCastInteger);
    uint32_t low =
        cast(cc::ast_builder_integer(c, ull, static_cast<int64_t>(v)), u,
             cc::AstCastInteger);
    uint32_t shifted =
        make(cc::AstNodeBinary, u, high,
             cc::ast_builder_integer(
                 c, cc::ast_builder_type_basic(cc::AstTypeInt), 64),
             0, lex::LexTokenLessLess, 0);
    uint32_t value =
        make(cc::AstNodeBinary, u, shifted, low, 0, lex::LexTokenPipe, 0);
    return cast(value, type(t, 0), cc::AstCastInteger);
}

/*
 * [basic.start.static]/2: a constant-initialized object of scalar types is
 * its bytes, as the target stores them (both targets are little-endian),
 * with no C node (PLAN-cxx-emit.md U3).  Written at `base` in `bytes`
 * (zeros already): a constant integer, enumeration, bool, float or double; a
 * Zero value; an array of such; a null pointer, a plain class of such (no virtual bases or
 * functions, no union, no bit-field, no const member).  False for anything
 * else, with `bytes` to be dropped.
 */
bool CLowering::raw_object_bytes(SemanticIndex index, QualifiedType object,
                                 uint64_t base, EntityIndex complete,
                                 uint64_t at, OwnedArray<uint8_t> &bytes,
                                 OwnedArray<cc::RawRelocation> &relocations)
{
    const SemanticNode &n = node(index);
    const struct Type &r = record(object);
    uint64_t size = analysis.size_of_type(object);
    if (base + size > bytes.size() ||
        analysis.holds_data_member_pointer(object))
        return false;
    if (n.kind == SemanticNode::Kind::Zero) {
        /* (a dynamic class's zero value is not zero bits: its table pointer) */
        if (r.kind == Type::Kind::ClassType)
            return !analysis.dynamic_of(r.entity);
        return r.kind == Type::Kind::Fundamental ||
               r.kind == Type::Kind::Enumeration || r.kind == Type::Kind::Array;
    }
    if (n.kind == SemanticNode::Kind::InitializerList) {
        NodeList items = analysis.semantics.nodes(
            n.as<SemanticNode::Kind::InitializerList>().elements_first());
        if (r.kind == Type::Kind::Array) {
            QualifiedType element = r.operand;
            uint64_t stride = analysis.size_of_type(element);
            if (!stride || element.cv().has(cv_const))
                return false;
            for (uint32_t i = 0;
                 i <
                 n.as<SemanticNode::Kind::InitializerList>().elements_count();
                 i++)
                if (!raw_object_bytes(items[i], element, base + i * stride, {},
                                      0, bytes, relocations))
                    return false;
            return true;
        }
        if (r.kind != Type::Kind::ClassType)
            return false;
        const Entity &x = analysis.entity_table[r.entity];
        if (x.details().virtual_base_count)
            return false;
        if (x.union_) {
            /* the active member's value alone, the rest of the bytes zero */
            if (n.as<SemanticNode::Kind::InitializerList>().elements_count() >
                    1 ||
                analysis.dynamic_of(r.entity) || x.details().base_count)
                return false;
            if (!n.as<SemanticNode::Kind::InitializerList>().elements_count())
                return true;
            EntityIndex active;
            if (n.as<SemanticNode::Kind::InitializerList>().union_member())
                active = n.entity_a();
            if (!active) {
                for (uint32_t i = 0; i < x.member_count && !active; i++)
                    if (analysis.initializer_member(
                            analysis.class_members[x.first_member + i]))
                        active = analysis.class_members[x.first_member + i];
            }
            if (!active)
                return false;
            const Entity &m = analysis.entity_table[active];
            return !m.bit_field && !m.type.cv().has(cv_const) &&
                   raw_object_bytes(items[0], m.type, base, {}, 0, bytes,
                                    relocations);
        }
        if (n.as<SemanticNode::Kind::InitializerList>().union_member())
            return false;
        if (!complete) {
            complete = r.entity;
            at = 0;
        }
        /* [basic.start.static]/2, [abi:class-types]: a constant dynamic
           object's table pointer is part of its value: the address point,
           in the complete object's table, of the group at this subobject */
        Optional<const DynamicClass &> dynamic = analysis.dynamic_of(r.entity);
        if (dynamic && !dynamic->primary_base) {
            if (analysis.entity_table[complete].details().virtual_base_count)
                return false;
            Optional<const DynamicClass &> whole =
                analysis.dynamic_of(complete);
            uint32_t group = 0;
            while (group < whole->group_count &&
                   analysis.vtable_groups[whole->first_group + group].offset !=
                       at)
                group++;
            if (group == whole->group_count)
                return false;
            TableSpec t;
            t.k = complete;
            t.layout = complete;
            uint32_t table = vtable(complete, n.at);
            if (!table)
                return false;
            TableShape sh;
            vtable_layout.table_shape(t, sh);
            cc::ast_builder_symbol_flags_add(c, table, cc::AstSymbolFlagUsed);
            relocations.append(
                {.offset = static_cast<uint32_t>(base),
                 .reference = table,
                 .addend = static_cast<int64_t>(sh.points[group] * 8),
                 .size = 8});
        }
        uint32_t item = 0;
        for (uint32_t i = 0;
             item <
             n.as<SemanticNode::Kind::InitializerList>().elements_count();
             i++) {
            if (i >= x.member_count)
                return false;
            EntityIndex member = analysis.class_members[x.first_member + i];
            if (!analysis.initializer_member(member))
                continue;
            const Entity &m = analysis.entity_table[member];
            uint64_t member_at = at + m.details().offset;
            /* (a base subobject is part of the complete object, a member
               is an object of its own) */
            EntityIndex member_complete;
            if (m.base_subobject)
                member_complete = complete;
            if (m.bit_field) {
                if (!raw_bit_field(items[item++], m, base, bytes))
                    return false;
                continue;
            }
            if (!raw_object_bytes(items[item++], m.type,
                                  base + m.details().offset, member_complete,
                                  member_at, bytes, relocations))
                return false;
        }
        return true;
    }
    /* the address of a variable of static storage duration or of a function:
       a relocation against its symbol (the walker's address constants) */
    if (r.kind == Type::Kind::Pointer && size == 8 &&
        n.kind != SemanticNode::Kind::Constant) {
        SemanticIndex place = index;
        for (;;) {
            const SemanticNode &x = node(place);
            if (x.kind == SemanticNode::Kind::Address) {
                place = x.as<SemanticNode::Kind::Address>().operand();
                break;
            }
            if (x.kind != SemanticNode::Kind::Conversion)
                return false;
            auto kind = x.conversion();
            if (kind == ConversionKind::ArrayToPointer ||
                kind == ConversionKind::FunctionToPointer) {
                place = x.as<SemanticNode::Kind::Conversion>().operand();
                break;
            }
            if (kind != ConversionKind::Pointer &&
                kind != ConversionKind::QualificationCast &&
                kind != ConversionKind::PointerCast)
                return false;
            place = x.as<SemanticNode::Kind::Conversion>().operand();
        }
        const SemanticNode &target = node(place);
        if (target.kind != SemanticNode::Kind::Entity ||
            !constants.static_lvalue(place))
            return false;
        const Entity &e = analysis.entity_table[target.entity_a()];
        /* (a reference's symbol is not the address of its object) */
        if (analysis.type_table[e.type.unqualified()].kind ==
                Type::Kind::LvalueReference ||
            analysis.type_table[e.type.unqualified()].kind ==
                Type::Kind::RvalueReference)
            return false;
        if (e.c11_thread_local || e.cxx_thread_local ||
            (e.kind != Entity::Kind::Variable &&
             e.kind != Entity::Kind::Function))
            return false;
        uint32_t sym = symbol(target.entity_a(), n.at);
        if (!sym)
            return false;
        cc::ast_builder_symbol_flags_add(
            c, sym, cc::AstSymbolFlagUsed | cc::AstSymbolFlagAddressTaken);
        relocations.append({.offset = static_cast<uint32_t>(base),
                            .reference = sym,
                            .addend = 0,
                            .size = 8});
        return true;
    }
    if (n.kind != SemanticNode::Kind::Constant ||
        n.evaluation != Constness::Constant ||
        n.type.unqualified() != object.unqualified())
        return false;
    /* a null pointer: zero bits, as the walker's null pointer constant */
    if (r.kind == Type::Kind::Pointer ||
        (r.kind == Type::Kind::Fundamental &&
         r.fundamental == FundamentalType::StdNullptrT))
        return !n.value && size == 8;
    bool scalar = r.kind == Type::Kind::Enumeration;
    uint64_t value = n.value;
    if (r.kind == Type::Kind::Fundamental) {
        scalar = fundamental_type_is_integral(r.fundamental);
        /* a float's bits as the target stores it, a double's as held */
        if (r.fundamental == FundamentalType::Float) {
            scalar = true;
            value = float_storage_bits(n.value);
        } else if (r.fundamental == FundamentalType::Double) {
            scalar = true;
        }
    }
    if (!scalar || (size != 1 && size != 2 && size != 4 && size != 8))
        return false;
    for (uint64_t i = 0; i < size; i++)
        bytes[base + i] = static_cast<uint8_t>(value >> (8 * i));
    return true;
}

/* a bit-field's constant, its width in bits written at the field's bit
   offset in the class at byte `base` (the bytes are zero already) */
bool CLowering::raw_bit_field(SemanticIndex index, const Entity &m,
                              uint64_t base, OwnedArray<uint8_t> &bytes)
{
    const SemanticNode &n = node(index);
    const Type &r = analysis.type_table[m.type.unqualified()];
    bool integral = r.kind == Type::Kind::Enumeration ||
                    (r.kind == Type::Kind::Fundamental &&
                     fundamental_type_is_integral(r.fundamental));
    uint64_t width = m.details().bit_width;
    uint64_t at = base * 8 + m.details().bit_offset;
    if (!integral || n.kind != SemanticNode::Kind::Constant ||
        n.evaluation != Constness::Constant || !width || width > 64 ||
        (at + width + 7) / 8 > bytes.size())
        return false;
    for (uint64_t i = 0; i < width; i++)
        if ((n.value >> i) & 1)
            bytes[(at + i) / 8] |= static_cast<uint8_t>(1u << ((at + i) % 8));
    return true;
}

/* the whole object of a variable as raw data, or false (a const object's
   reads are folded from its initializer: the walker needs the body) */
bool CLowering::raw_object(uint32_t s, QualifiedType object,
                           SemanticIndex definition)
{
    if (object.cv().has(cv_const) &&
        analysis.type_table[object.unqualified()].kind != Type::Kind::Array &&
        !analysis.is_class_type(object))
        return false;
    uint64_t size = analysis.size_of_type(object);
    if (!size || size > 4096)
        return false;
    OwnedArray<uint8_t> bytes;
    bytes.resize(size);
    for (uint8_t &b : bytes)
        b = 0;
    OwnedArray<cc::RawRelocation> relocations;
    if (!raw_object_bytes(definition, object, 0, {}, 0, bytes, relocations))
        return false;
    cc::ast_builder_symbol_raw_data(c, s, bytes.data(), bytes.size(),
                                    relocations.data(), relocations.size());
    return true;
}

bool CLowering::variable_definition(EntityIndex e)
{
    const Entity &x = analysis.entity_table[e];
    uint32_t s = symbol(e, 0);
    if (!s)
        return false;
    if (!static_zero_initialization(x, s, 0))
        return false;
    QualifiedType object;
    EntityIndex destructor = element_destructor(x.type, object);
    /* a thread's object is made and destroyed by no code yet, whether or
       not it has an initializer */
    if (x.c11_thread_local && !x.cxx_thread_local && destructor) {
        TokenIndex at;
        if (x.definition)
            at = node(x.definition).at;
        return fail("a _Thread_local variable initialized or destroyed "
                    "at run time",
                    at);
    }
    if (x.wide_value) {
        /* [basic.start.static]/2: constant-initialized with a 128-bit
           value the evaluator found (semantic_analysis::wide_variables) */
        cc::ast_builder_symbol_body(
            c, s, wide_integer(x.type, analysis.wide_variable_value(e)));
        cc::ast_builder_symbol_flags_add(c, s, cc::AstSymbolFlagDefined);
        if (exports_thread_wrapper(e))
            return thread_entry(e, TokenIndex()) != SIZE_MAX;
        return true;
    }
    if (x.definition && !x.c11_thread_local &&
        constants.constant_extended_temporary(x.definition)) {
        uint32_t address = extended_temporary_data(e, x.definition);
        if (!address)
            return false;
        cc::ast_builder_symbol_body(c, s, address);
        cc::ast_builder_symbol_flags_add(c, s, cc::AstSymbolFlagDefined);
        return true;
    }
    if (x.definition) {
        /* [basic.start.static]/2: constant initialization; anything else is
           dynamic initialization, which needs code before main */
        if (!constants.constant_initializer(x.definition) &&
            !needs_run_time(x.definition))
            return fail("a constant whose value analysis does not know",
                        node(x.definition).at);
        bool constant = constants.constant_initializer(x.definition);
        /* clang: "initializer for thread-local variable must be a constant
           expression", "type of thread-local variable has non-trivial
           destruction" */
        if (x.c11_thread_local && !x.cxx_thread_local && !constant)
            return fail("a _Thread_local variable initialized or destroyed "
                        "at run time",
                        node(x.definition).at);
        /* [dcl.constinit]/2: never code before main for its value */
        if (!constant && x.constinit_)
            return fail("a constinit variable whose initialization is not "
                        "emitted as data",
                        node(x.definition).at);
        if (!constant) {
            /* [basic.start.static]/2: zero-initialized, then initialized
               by dynamic_initialization */
            cc::ast_builder_symbol_flags_add(c, s, cc::AstSymbolFlagDefined);
            if (needs_thread_wrapper(e)) {
                if (tokens.files.behavior.microsoft_abi)
                    return fail("a thread_local variable with dynamic "
                                "initialization under the Microsoft ABI "
                                "(the TLS callbacks are not written)",
                                node(x.definition).at);
                return thread_initializer(e);
            }
            return global_initializer(e, false);
        }
        if (!raw_object(s, x.type, x.definition)) {
            uint32_t init = expression(x.definition);
            if (!init)
                return false;
            cc::ast_builder_symbol_body(c, s, init);
        }
        if (destructor && !needs_thread_wrapper(e)) {
            /* [basic.start.term]/1: constant-initialized, its destructor
               registered at start-up */
            if (!global_initializer(e, true))
                return false;
        }
    } else {
        if (destructor && !needs_thread_wrapper(e)) {
            /* [basic.start.term]/1: zero-initialized (no non-trivial
               default constructor), its destructor registered */
            if (!global_initializer(e, true))
                return false;
        }
    }
    cc::ast_builder_symbol_flags_add(c, s, cc::AstSymbolFlagDefined);
    if (needs_thread_wrapper(e))
        return thread_initializer(e);
    if (exports_thread_wrapper(e))
        return thread_entry(e, TokenIndex()) != SIZE_MAX;
    return true;
}

/* [temp.explicit]/10: an explicit instantiation definition defines the
   members it names, whether used or not: one whose body the analysis could
   not follow (left undefined, instantiated_member_body) is this unit's
   refusal, never a definition silently missing from it */
bool CLowering::explicit_instantiations_complete()
{
    for (EntityIndex f{1}; f.index() < analysis.entity_table.size(); f++) {
        const Entity &x = analysis.entity_table[f];
        if (x.kind != Entity::Kind::Function || !x.details().unsupported_body ||
            x.deleted ||
            analysis.explicitly_instantiated(f) !=
                EntityDetails::InstantiationKind::Definition)
            continue;
        /* (the refusal a use of it would report) */
        if (!symbol(f, TokenIndex{}))
            return false;
    }
    return true;
}

/* whether function type t returns or takes by value, reference or pointer
   a specialization the analysis never defined or declared as a class */
bool CLowering::names_unanalysed_class(QualifiedType t) const
{
    const struct Type &f = analysis.type_table[t.unqualified()];
    if (f.kind != Type::Kind::Function)
        return false;
    for (uint32_t i = 0; i <= f.parameter_count; i++) {
        QualifiedType p = f.operand;
        if (i < f.parameter_count)
            p = analysis.type_table.parameters(t.unqualified())[i];
        while (analysis.type_table[p.unqualified()].kind ==
                   Type::Kind::Pointer ||
               analysis.type_table[p.unqualified()].kind ==
                   Type::Kind::LvalueReference ||
               analysis.type_table[p.unqualified()].kind ==
                   Type::Kind::RvalueReference)
            p = analysis.type_table[p.unqualified()].operand;
        const struct Type &r = analysis.type_table[p.unqualified()];
        if (r.kind == Type::Kind::ClassType &&
            analysis.entity_table[r.entity].kind != Entity::Kind::ClassType)
            return true;
    }
    return false;
}

bool CLowering::translation_unit()
{
    if (!cplusplus::analysis_complete(analysis, failure))
        return false;
    if (!explicit_instantiations_complete())
        return false;
    for (TokenIndex t : analysis.file_asms) {
        OwnedBuffer text;
        gnu_asm_string_value(tokens, t, text);
        cc::AstBuilderAsmText asm_text;
        asm_text.text = text.data();
        asm_text.length = text.size();
        cc::ast_builder_file_asm(c, asm_text);
    }
    /* the namespace-scope functions and variables, in the order they are
       first declared */
    for (const DeclaredName &d : analysis.declared_names) {
        if (!d.entity)
            continue;
        const Entity &x = analysis.entity_table[d.entity];
        if (x.kind != Entity::Kind::Function &&
            x.kind != Entity::Kind::Variable)
            continue;
        if (x.automatic || enclosing_function(d.entity))
            continue;
        /* with a prefix: a prefix's declaration with no
           definition gets its symbol where it is used, not in every
           translation unit */
        if (d.entity.index() < analysis.prefix_entities && analysis.prefix_lazy)
            continue;
        if (x.enclosing &&
            analysis.entity_table[x.enclosing].kind == Entity::Kind::None)
            continue;
        /* a function with a placeholder return type never defined: its
           name is in no expression ([dcl.spec.auto]/11), so it needs no
           symbol (clang emits none).  Likewise one whose body is not
           analysed and left the placeholder undeduced: a use of it
           reports why (symbol) */
        if (x.kind == Entity::Kind::Function &&
            (!x.defined || x.details().unsupported_body)) {
            bool undeduced = !x.defined && x.placeholder_return;
            QualifiedType rt =
                analysis.type_table[x.type.unqualified()].operand;
            while (!undeduced && rt.unqualified()) {
                const struct Type &r = analysis.type_table[rt.unqualified()];
                if (r.kind == Type::Kind::Placeholder)
                    undeduced = true;
                else if (r.kind == Type::Kind::Pointer ||
                         r.kind == Type::Kind::LvalueReference ||
                         r.kind == Type::Kind::RvalueReference)
                    rt = r.operand;
                else
                    break;
            }
            if (undeduced)
                continue;
        }
        /* a deleted function: no symbol ([dcl.fct.def.delete]) */
        if (x.kind == Entity::Kind::Function && x.deleted)
            continue;
        /* a function declared, not defined, whose symbol is not mangled
           yet (a specialization of a template whose signature names a
           dependent decltype): a use of it fails where it is.
           [impl.clang] a specialization for a closure unique to the
           translation unit: its symbol made at its first use, which
           numbers the closure (itanium_mangler) */
        if (!x.defined || x.instantiation) {
            OwnedBuffer probe;
            analysis.number_closures = false;
            bool mangled = itanium_symbol_name(analysis, tokens.pp, d.entity,
                                               probe.get(), 0);
            analysis.number_closures = true;
            if (!mangled)
                continue;
        }
        /* [temp.inst]/2: a specialization is instantiated only where it
           must be complete: a function template's specialization that only
           names one in its signature (its use is where it is reported) is
           declared at that use */
        if (x.kind == Entity::Kind::Function && x.instantiation &&
            names_unanalysed_class(x.type))
            continue;
        declaring_symbols = true;
        bool made = symbol(d.entity, 0);
        declaring_symbols = false;
        if (!made)
            return false;
    }
    /* [basic.start.dynamic]/3.1: a variable is initialized in the order
       of its definition, not of a declaration before it (llvm-pdbutil.h's
       extern cl::opt, defined after the cl::SubCommand it registers in):
       the declared name that is its definition, the last one not after
       the definition's initializer */
    OwnedArray<uint32_t, EntityIndex> defining_name;
    for (uint32_t i = 0; i < analysis.declared_names.size(); i++) {
        const DeclaredName &d = analysis.declared_names[i];
        if (!d.entity || d.kind != Entity::Kind::Variable)
            continue;
        const Entity &x = analysis.entity_table[d.entity];
        /* (an instantiated or inline one's initialization is unordered
           or partially ordered, [basic.start.dynamic]/1: kept where it
           was) */
        if (!x.definition || x.instantiation || x.inline_ ||
            node(x.definition).at < d.id)
            continue;
        while (defining_name.size() <= d.entity.index())
            defining_name.append(UINT32_MAX);
        defining_name[d.entity] = i;
    }
    /* the thread wrappers a function built without a C body asks for,
       made before any function (they are made inside a C body otherwise) */
    if (cc::ast_builder_options(c)->vir_aid.cxx_skip_body) {
        /* ([basic.stc.thread], clang: an external declaration nothing names
           has no wrapper) */
        OwnedArray<uint8_t, EntityIndex> named;
        named.resize(analysis.entity_table.size());
        for (uint8_t &flag : named)
            flag = 0;
        for (SemanticIndex i(1); analysis.semantics.contains(i); i++) {
            const SemanticNode &x = analysis.semantics[i];
            if (x.kind == SemanticNode::Kind::Entity && x.entity_a())
                named[x.entity_a()] = 1;
        }
        for (EntityIndex k{1}; k.index() < analysis.entity_table.size(); k++) {
            const Entity &t = analysis.entity_table[k];
            if (t.kind == Entity::Kind::Variable && t.c11_thread_local &&
                !t.automatic && (t.defined || named[k]) &&
                needs_thread_wrapper(k) &&
                thread_entry(k, TokenIndex()) == SIZE_MAX)
                return false;
        }
    }
    /* by entity: those of declared_names seen */
    OwnedArray<uint8_t, EntityIndex> done;
    for (uint32_t i = 0; i < analysis.declared_names.size(); i++) {
        const DeclaredName &d = analysis.declared_names[i];
        if (!d.entity)
            continue;
        if (d.entity.index() < defining_name.size() &&
            defining_name[d.entity] != UINT32_MAX &&
            defining_name[d.entity] != i)
            continue;
        const Entity &x = analysis.entity_table[d.entity];
        /* a deleted function has no code ([dcl.fct.def.delete]) */
        if (!x.defined || x.automatic || enclosing_function(d.entity) ||
            x.deleted)
            continue;
        if (x.enclosing &&
            analysis.entity_table[x.enclosing].kind == Entity::Kind::None)
            continue;
        /* [temp.explicit]/11: an explicit instantiation declaration's
           specialization is defined in another translation unit (clang
           emits none, not even an inline one) */
        if (analysis.explicitly_instantiated(d.entity) ==
            EntityDetails::InstantiationKind::Declaration)
            continue;
        while (done.size() <= d.entity.index())
            done.append(0);
        if (done[d.entity])
            continue;
        done[d.entity] = 1;
        if (x.kind == Entity::Kind::Function) {
            if (!function_definition_or_drop(d.entity))
                return false;
        } else if (x.kind == Entity::Kind::Variable) {
            if (!variable_definition(d.entity))
                return false;
        }
    }
    if (!(initializers.empty() && constant_initializers.empty() &&
          constant_member_initializers.empty() &&
          prioritized_initializers.empty()) &&
        !dynamic_initialization())
        return false;
    /* (after every definition, whose initializers it calls) */
    if (!thread_initialization())
        return false;
    /* [abi:vague-vtable]: the virtual table of each class whose key
       function this translation unit defines */
    for (EntityIndex k{1}; k.index() < analysis.entity_table.size(); k++) {
        Optional<const DynamicClass &> d = analysis.dynamic_of(k);
        if (d && d->key_function &&
            analysis.entity_table[d->key_function].defined && !vtable(k, 0))
            return false;
        /* [temp.explicit]/10, [impl.clang]: an explicit instantiation
           definition of a polymorphic class emits its virtual table, though
           none of the members it defines (all excluded from explicit
           instantiation, libc++'s _LIBCPP_HIDE_FROM_ABI ones) uses it */
        if (d && analysis.entity_table[k].details().explicitly_instantiated ==
                     EntityDetails::InstantiationKind::Definition) {
            uint32_t table = vtable(k, 0);
            if (!table)
                return false;
            cc::ast_builder_symbol_keep(c, table);
        }
        if (d && d->key_function &&
            analysis.entity_table[d->key_function].defined) {
            /* [impl.clang]: the key function of the run-time library's
               class of the fundamental types' type_info objects */
            OwnedBuffer qualified;
            qualified_entity_name(k, qualified.get());
            if (qualified.size() == 35 &&
                !memcmp(qualified.data(), "__cxxabiv1::__fundamental_type_info",
                        35) &&
                !fundamental_typeinfos())
                return false;
        }
    }
    /* the member functions defined, in the order of their definitions,
       and the functions friend declarations define ([class.friend]/6) */
    for (const SemanticAnalysis::DefinitionRecord &d : analysis.definitions) {
        const Entity &x = analysis.entity_table[d.entity];
        bool friend_ = analysis.defined_by_friend(d.entity);
        if (!x.defined && !friend_)
            continue;
        if (x.kind != Entity::Kind::Function ||
            (!friend_ &&
             (!x.enclosing || analysis.entity_table[x.enclosing].kind !=
                                  Entity::Kind::ClassType)))
            continue;
        if (analysis.explicitly_instantiated(d.entity) ==
            EntityDetails::InstantiationKind::Declaration)
            continue;
        if (!function_definition_or_drop(d.entity))
            return false;
    }
    /* a complete object variant uses virtual tables, and so functions that
       wait for a use, which may use further variants */
    for (bool again = true; again;) {
        if (!lower_waiting_functions() || !complete_variants())
            return false;
        again = worklist.waiting_used();
    }
    /* (not while a function that takes the handle is being built) */
    if (noop_coro_symbol &&
        !direct_function(EntityIndex(), noop_coro_symbol, TokenIndex(), 0,
                         {.kind = codegen::Synthesis::Kind::Calls}))
        return false;
    if (!*failure.what)
        non_throwing_inference();
    return !*failure.what;
}

void CLowering::note_call_may_throw(EntityIndex callee,
                                    QualifiedType function_type)
{
    if (record(function_type).non_throwing)
        return;
    if (callee && analysis.entity_table[callee].kind == Entity::Kind::Function)
        throwing_callees.append(callee);
    else
        body_may_throw = true;
}

void CLowering::non_throwing_inference()
{
    OwnedArray<uint8_t, EntityIndex> may_throw;
    infer_may_throw(analysis.entity_table.size(), throw_summaries,
                    throw_record_callees, may_throw);
    /* (a function lowered twice, as its base and complete object
       variants, has a record of each: the same body) */
    ::Ast *a = cc::ast_builder_ast(c);
    for (const ThrowRecord &r : throw_records) {
        /* a call to it needs no landing pad, as clang's to a function it found nounwind */
        if (!may_throw[r.function] && r.symbol)
            cc::ast_builder_symbol_flags_add(c, r.symbol,
                                             cc::AstSymbolFlagNothrow);
        if (!r.wrapper || may_throw[r.function])
            continue;
        const cc::Node &wrapper = a->nodes[r.wrapper];
        a->lists[wrapper.b] = r.guarded;
    }
}

/* the waiting functions a lowered definition uses, until none is left
   that one uses; the others have no code */
bool CLowering::lower_waiting_functions()
{
    ScopedValue<bool> waiting(lowering_waiting, true);
    return worklist.drain_waiting(
        [&](EntityIndex e) { return function_definition_or_drop(e); });
}

} // namespace cplusplus::lowering

namespace cplusplus
{

using lowering::CLowering;

/* the first refusal of the declaration holder, none if there is none */
static Optional<const UnsupportedConstruct &>
refusal_of_holder(const SemanticAnalysis &analysis, SyntaxRef holder)
{
    for (const AnalysedDeclaration &d : analysis.declarations)
        if (d.has_unsupported && d.node.first_token() == holder.first_token() &&
            d.node.end_token() == holder.end_token())
            return analysis.unsupported[d.first_unsupported];
    for (size_t i = 1; i < analysis.unsupported.size(); i++) {
        const UnsupportedConstruct &u = analysis.unsupported[i];
        if (u.node.first_token() >= holder.first_token() &&
            u.node.first_token() < holder.end_token())
            return u;
    }
    return none_value;
}

/* follows the holders from u to the refusal the others come from */
static void root_cause(const SemanticAnalysis &analysis,
                       const UnsupportedConstruct &u, LoweringFailure &why)
{
    const UnsupportedConstruct *root = &u;
    /* (a bound: holders could name each other) */
    for (unsigned step = 0; step < 8 && root->holder; step++) {
        Optional<const UnsupportedConstruct &> next =
            refusal_of_holder(analysis, root->holder);
        if (!next || &*next == root)
            break;
        root = &*next;
    }
    if (root == &u)
        return;
    why.cause_at = root->node.first_token();
    why.cause_subclause = root->subclause;
    why.cause_detail = root->detail;
    why.cause_file = root->file;
    why.cause_line = root->line;
}

bool analysis_complete(const SemanticAnalysis &analysis, LoweringFailure &why)
{
    for (const AnalysedDeclaration &d : analysis.declarations)
        if (d.result != AnalysisResult::WellFormed) {
            why.at = d.node.first_token();
            if (d.result == AnalysisResult::Unsupported && d.has_unsupported) {
                const UnsupportedConstruct &u =
                    analysis.unsupported[d.first_unsupported];
                why.subclause = u.subclause;
                why.file = u.file;
                why.line = u.line;
                why.function = u.function;
                why.detail = u.detail;
                why.at = u.node.first_token();
                root_cause(analysis, u, why);
            }
            why.what = "a declaration that is not well-formed";
            why.front_end = true;
            if (d.result == AnalysisResult::NotParsed) {
                why.what = "a declaration the parser kept as tokens";
                /* the first part of it the parser kept, and why */
                auto node = d.node;
                for (const Parser::UnparsedReason &r :
                     analysis.parsed().unparsed_reasons)
                    if (r.first >= node.first_token() &&
                        r.first < node.end_token() && *r.expected) {
                        why.parse_at = r.at;
                        why.expected = r.expected;
                        if (r.subclause)
                            why.parse_subclause = r.subclause;
                        why.later_step = r.later_step;
                        break;
                    }
            }
            return false;
        }
    return true;
}

bool lower_translation_unit(SemanticAnalysis &analysis, TokenStream &tokens,
                            cc::Context *c, int target, LoweringFailure &why,
                            const char *main_path, bool rtti,
                            bool inlines_hidden, int default_visibility)
{
    CLowering lowering(analysis, tokens, c, target, main_path, rtti,
                       inlines_hidden, default_visibility);
    /* [impl.clang]: the closures unique to the translation unit numbered
       in the order their symbols are made (itanium_mangler) */
    analysis.unnumbered_closures.clear();
    analysis.number_closures = true;
    bool lowered = lowering.translation_unit();
    why = lowering.failure;
    return lowered;
}

} // namespace cplusplus
