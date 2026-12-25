/* definitions.cpp: definitions: functions, variables, the translation unit (emit-internal.h) */
#include "common/int128.h"
#include <algorithm>

#include "codegen/x86-stencil.h"
#include "emit-internal.h"
#include "frontend/cplusplus/print.h"

namespace cplusplus::emission
{

bool CEmitter::definition_body(sema::Declared e, uint32_t s, int variant)
{
    const Entity &x = analysis.entity_table[e];
    const SemanticNode &body = node(x.definition);
    if (x.details().target_features) {
        const char *features =
            analysis.target_strings.data() + x.details().target_features - 1;
        cc::ast_builder_symbol_target(c, s, features, strlen(features));
    }
    labels.clear();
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
            p = symbol(analysis.declared_of_field(items[i]), body.at);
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
    structor_this = {};
    vtt_parameter = 0;
    if (variant) {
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
    /* [impl.clang] the parameters destroyed here, not by the caller: their
       address is taken.  An inheriting constructor hands its own on to the
       constructor it inherits, which destroys them */
    if (!x.details().inherited_constructor)
        for (uint32_t i = implicit;
             i < body.as<SemanticNode::Kind::FunctionBody>().parameters_count();
             i++) {
            if (!analysis.destroyed_by_callee(types[i - implicit]))
                continue;
            /* (the VTT parameter is after this) */
            uint32_t at = i;
            if (variant == 2 && i)
                at++;
            cc::ast_builder_symbol_flags_add(c, parameters[at],
                                             cc::AstSymbolFlagAddressTaken);
        }
    /* the direct builder only: no C body, but the static locals'
           definitions (their symbols hold their initializers) */
    define_static_locals(body.as<SemanticNode::Kind::FunctionBody>().block());
    /* (a function-try-block's handlers, [except.pre]/1) */
    if (body.as<SemanticNode::Kind::FunctionBody>().handlers()) {
        const SemanticNode &handlers =
            node(body.as<SemanticNode::Kind::FunctionBody>().handlers());
        NodeList catches = analysis.semantics.nodes(
            handlers.as<SemanticNode::Kind::TryStatement>().handlers_first());
        for (uint32_t i = 0;
             i <
             handlers.as<SemanticNode::Kind::TryStatement>().handlers_count();
             i++)
            define_static_locals(catches[i]);
    }
    if (*failure.what)
        return false;
    cc::ast_builder_symbol_define(
        c, s, parameters.data(), parameters.size(),
        tokens.location(
            node(body.as<SemanticNode::Kind::FunctionBody>().block()).at));
    in_function = false;
    defining_symbol = 0;
    structor_variant = 0;
    structor_this = {};
    vtt_parameter = 0;
    /* -Wpsabi of the definition: its sites, not its statements */
    psabi_definition(e, s, body, parameters);
    return direct_function(e, s, body.at, variant);
}

/* [stmt.dcl]/4: the symbols of a static local the direct builder's code
   uses: its data when constant-initialized, else the guard and the runtime
   calls of the guarded initialization (the code itself is the builder's) */
void CEmitter::static_local_symbols(const SemanticNode &n)
{
    sema::Declared e = n.declared_a();
    const Entity &x = analysis.entity_table[e];
    QualifiedType object;
    Optional<sema::Function> destructor = element_destructor(x.type, object);
    /* [impl.clang] no_destroy: no registration of the destructor */
    if (x.gnu_flags.has(GnuFlag::NoDestroy))
        destructor = {};
    SemanticIndex init =
        n.as<SemanticNode::Kind::DeclarationStatement>().initializer();
    bool constant = constants.static_initialized(e, init);
    uint32_t s = symbol(e, n.at);
    if (!s)
        return;
    if (init && constant && !raw_object(s, x.type, init, e)) {
        fail("a constant initializer that is not emitted as data", n.at);
        return;
    }
    if (!init && analysis.holds_data_member_pointer(x.type)) {
        if (record(x.type).kind != Type::Kind::PointerToMember) {
            fail("a pointer to data member zero-initialized as part of an "
                 "object",
                 n.at);
            return;
        }
        if (!null_object_data(x.type, s, n.at))
            return;
    }
    if (destructor || !constant) {
        if (destructor) {
            /* (its destroying function and registration symbols are made
               as the statements are) */
            static_destruction(analysis.declared_of(e), n.at);
            if (*failure.what)
                return;
        }
        guarded_static_symbols(analysis.declared_of(e));
        return;
    }
    cc::ast_builder_symbol_flags_add(c, s, cc::AstSymbolFlagDefined);
    /* [impl.clang]: a static local is emitted with its function, referred to
       or not; an inline function's where the function is */
    cc::ast_builder_symbol_with_function(c, s, symbols[enclosing_function(e)]);
}

/* the static locals declared in the statement n */
void CEmitter::define_static_locals(SemanticIndex n)
{
    if (!n || *failure.what || !analysis.semantics.contains(n))
        return;
    using Kind = SemanticNode::Kind;
    const SemanticNode &x = node(n);
    switch (x.kind) {
    case Kind::DeclarationStatement: {
        EntityIndex variable = x.as<Kind::DeclarationStatement>().variable();
        if (analysis.entity_table[variable].kind == Entity::Kind::Variable &&
            !analysis.entity_table[variable].automatic)
            static_local_symbols(x);
        else
            define_static_locals_in(
                x.as<Kind::DeclarationStatement>().initializer());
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
        /* after a return, up to a statement that may hold a label */
        bool returned = false;
        for (uint32_t i = 0; i < count; i++) {
            const SemanticNode &item = node(items[i]);
            if (item.kind == Kind::ReturnStatement)
                returned = true;
            else if (item.kind != Kind::DeclarationStatement &&
                     item.kind != Kind::ExpressionStatement)
                returned = false;
            if (returned && item.kind == Kind::DeclarationStatement &&
                unreached_static(item))
                continue;
            define_static_locals(items[i]);
        }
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
void CEmitter::define_static_locals_in(SemanticIndex n)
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
    case Kind::Conditional: {
        auto conditional = x.as<Kind::Conditional>();
        define_static_locals_in(conditional.condition());
        define_static_locals_in(conditional.when_true());
        define_static_locals_in(conditional.when_false());
        return;
    }
    case Kind::Call: {
        auto call = x.as<Kind::Call>();
        NodeList arguments = analysis.semantics.nodes(call.arguments_first());
        for (uint32_t i = 0; i < call.arguments_count(); i++)
            define_static_locals_in(arguments[i]);
        return;
    }
    default:
        return;
    }
}

bool CEmitter::direct_declined(Optional<sema::Declared> e, const char *why,
                               TokenIndex at)
{
    const cc::Options *o = cc::ast_builder_options(c);
    /* (a failure path that did not say why: an internal defect to find) */
    if (!why || !*why)
        why = "internal: the direct builder refused without a reason";
    if (o->vir_aid.report) {
        /* -fvir-report: why the C lowering compiles it */
        OwnedBuffer name;
        if (e)
            spelling(e.value(), name);
        fprintf(stderr, "vir: %.*s: not prebuilt: %s\n",
                static_cast<int>(name.size()), name.data(), why);
    }
    /* no silent fallback */
    fail(why, at);
    return false;
}

uint32_t CEmitter::location_of(TokenIndex at)
{
    return this->tokens.location(at);
}

uint32_t CEmitter::variable_of(sema::Declared e)
{
    CEmitter *l = this;
    if (l->symbols[e])
        return l->symbols[e];
    /* (made here when the C body is not lowered: -g's variables) */
    return l->symbol(e, TokenIndex());
}

codegen::SymbolIndex CEmitter::symbol_of(sema::Declared e)
{
    CEmitter *l = this;
    return {.index = l->symbol(e, TokenIndex())};
}

void CEmitter::keep_symbol(codegen::SymbolIndex s)
{
    cc::ast_builder_symbol_keep(c, s.index);
}

codegen::SymbolIndex CEmitter::vcall_thunk_of(sema::Function f)
{
    return {.index = vcall_thunk(f, TokenIndex())};
}

codegen::SymbolIndex CEmitter::special_symbol_of(sema::Function e)
{
    CEmitter *l = this;
    return {.index = l->special_callee(e, TokenIndex())};
}

bool CEmitter::eh_symbols(uint32_t *personality, uint32_t *begin_catch,
                          uint32_t *terminate, uint32_t *end_catch,
                          uint32_t *rethrow)
{
    CEmitter *l = this;
    const cc::Options *o = cc::ast_builder_options(l->c);
    /* (the tables are written with the unwind information, for ELF) */
    if ((!o->cfi && !o->ms_eh) || o->target == pp::PpDarwin)
        return false;
    cc::ast_builder_exceptions_ready(l->c, true);
    cc::ast_builder_exception_symbols(l->c, personality, begin_catch,
                                      terminate);
    *end_catch = cc::ast_builder_end_catch_function(l->c);
    if (!l->cxa_rethrow)
        l->runtime_symbol(l->cxa_rethrow, "__cxa_rethrow", l->void_type);
    *rethrow = l->cxa_rethrow;
    return true;
}

bool CEmitter::throw_symbols(Optional<const SemanticNode &> n,
                             codegen::ThrowSymbols *out)
{
    CEmitter *l = this;
    cc::AstQualifiedType v = l->pointer_to(l->void_type);
    cc::AstQualifiedType size =
        cc::ast_builder_type_basic(cc::AstTypeUnsignedLong);
    std::array<cc::AstQualifiedType, 3> pointers = {v, v, v};
    l->runtime_symbol(l->cxa_rethrow, "__cxa_rethrow", l->void_type);
    out->rethrow = l->cxa_rethrow;
    if (!n)
        return out->rethrow != 0;
    l->runtime_symbol(l->cxa_allocate_exception, "__cxa_allocate_exception", v,
                      {&size, 1});
    l->runtime_symbol(l->cxa_free_exception, "__cxa_free_exception",
                      l->void_type, {pointers.data(), 1});
    l->runtime_symbol(l->cxa_throw, "__cxa_throw", l->void_type,
                      {pointers.data(), 3});
    out->allocate = l->cxa_allocate_exception;
    out->free = l->cxa_free_exception;
    out->thrown = l->cxa_throw;
    /* [ext:microsoft_throw] __cxa_throw's second argument is the ThrowInfo, which libvccrt's __cxa_throw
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
    Optional<sema::Function> destructor = l->element_destructor(
        n->as<SemanticNode::Kind::ThrowException>().thrown(), element);
    if (destructor) {
        out->destructor = l->special_callee(destructor.value(), n->at);
        if (!out->destructor)
            return false;
        cc::ast_builder_symbol_flags_add(l->c, out->destructor,
                                         cc::AstSymbolFlagAddressTaken);
    }
    return out->type != 0;
}

codegen::SymbolIndex CEmitter::typeinfo_symbol(TypeIndex t, TokenIndex at)
{
    return {.index = this->exception_type_object(t, at)};
}

codegen::SymbolIndex CEmitter::cpu_symbol(const char *name, uint32_t words)
{
    CEmitter *l = this;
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

uint32_t CEmitter::constant_words(const uint32_t *words, uint32_t count)
{
    ConstantWords made = {.words = {}, .count = count, .symbol = 0};
    std::copy_n(words, count, made.words.begin());
    for (const ConstantWords &v : constant_vectors)
        if (v.count == count && v.words == made.words)
            return v.symbol;
    cc::AstQualifiedType t = cc::ast_builder_type_array(
        c,
        cc::ast_builder_type_qualified(
            c, cc::ast_builder_type_basic(cc::AstTypeUnsignedInt),
            cc::AstQualifierConst),
        count, true);
    OwnedBuffer name;
    print(name.get(), ".L__vector.", ++generated_suffix);
    made.symbol =
        cc::ast_builder_symbol(c, cc::AstSymbolVariable, name.data(),
                               name.size(), t, cc::AstStorageStatic, 0, 0);
    std::array<uint8_t, sizeof made.words> bytes = {};
    for (uint32_t i = 0; i < count * 4; i++)
        bytes[i] = static_cast<uint8_t>(words[i / 4] >> (8 * (i % 4)));
    cc::ast_builder_toplevel(c, made.symbol);
    cc::ast_builder_symbol_align(c, made.symbol, 64);
    cc::ast_builder_symbol_raw_data(c, made.symbol, bytes.data(), count * 4);
    cc::ast_builder_symbol_flags_add(c, made.symbol,
                                     cc::AstSymbolFlagDefined |
                                         cc::AstSymbolFlagUsed |
                                         cc::AstSymbolFlagAddressTaken);
    constant_vectors.append(made);
    return made.symbol;
}

uint32_t CEmitter::label_reference(uint32_t identifier)
{
    CEmitter *l = this;
    return cc::ast_builder_label_reference(l->c, l->label(identifier));
}

uint32_t CEmitter::label_address(uint32_t identifier)
{
    CEmitter *l = this;
    return cc::ast_builder_label_address_taken(l->c, l->label(identifier));
}

bool CEmitter::asm_statement(const SemanticNode &n, uint32_t *index)
{
    CEmitter *l = this;
    for (size_t i = l->asm_records.size(); i-- > 0;)
        if (l->asm_records[i].node == n) {
            *index = l->asm_records[i].index;
            return true;
        }
    if (!l->asm_statement(n))
        return false;
    *index = l->asm_records.back().index;
    return true;
}

bool CEmitter::filter_symbols(sema::Function e, uint32_t *types, uint32_t room,
                              uint32_t *count, uint32_t *unexpected)
{
    CEmitter *l = this;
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
        cc::AstQualifiedType v = l->pointer_to(l->void_type);
        l->runtime_symbol(l->call_unexpected_function, "__cxa_call_unexpected",
                          l->void_type, {&v, 1});
    }
    *unexpected = l->call_unexpected_function;
    return *unexpected != 0;
}

bool CEmitter::instrument_symbols(uint32_t *enter, uint32_t *exit)
{
    CEmitter *l = this;
    cc::AstQualifiedType v = l->pointer_to(l->void_type);
    std::array<cc::AstQualifiedType, 2> parameters = {v, v};
    l->runtime_symbol(l->enter_hook, "__cyg_profile_func_enter", l->void_type,
                      {parameters.data(), 2});
    l->runtime_symbol(l->exit_hook, "__cyg_profile_func_exit", l->void_type,
                      {parameters.data(), 2});
    *enter = l->enter_hook;
    *exit = l->exit_hook;
    return *enter && *exit;
}

void CEmitter::static_temporaries_of(sema::Declared e,
                                     codegen::StaticGuard *out)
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

bool CEmitter::global_guard(sema::Declared e, codegen::StaticGuard *out)
{
    CEmitter *l = this;
    l->declare_atexit(l->analysis.entity_table[e].c11_thread_local);
    uint32_t registered = l->cxa_atexit;
    if (l->analysis.entity_table[e].c11_thread_local)
        registered = l->cxa_thread_atexit;
    *out = {.atexit = registered, .dso_handle = l->dso_handle};
    l->static_temporaries_of(e, out);
    return true;
}

bool CEmitter::direct_calls(uint32_t s, const OwnedArray<uint32_t> &callees)
{
    return direct_thread_calls(s, 0, callees);
}

bool CEmitter::direct_thread_calls(uint32_t s, uint32_t guard,
                                   const OwnedArray<uint32_t> &callees)
{
    return direct_function(EntityIndex(), s, TokenIndex(), 0,
                           {.kind = codegen::Synthesis::Kind::Calls,
                            .calls = {callees.data(), callees.size()},
                            .guard = guard,
                            .model = thread_model(true)});
}

bool CEmitter::direct_destroy_array(uint32_t s, uint32_t object,
                                    QualifiedType type, TokenIndex at,
                                    bool per_thread)
{
    QualifiedType element;
    Optional<sema::Function> destructor = element_destructor(type, element);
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
int CEmitter::thread_model(bool local) const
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

codegen::SymbolIndex CEmitter::memset_symbol()
{
    CEmitter *l = this;
    cc::AstQualifiedType v = l->pointer_to(l->void_type);
    cc::AstQualifiedType size =
        cc::ast_builder_type_basic(cc::AstTypeUnsignedLong);
    std::array<cc::AstQualifiedType, 3> parameters = {
        v, cc::ast_builder_type_basic(cc::AstTypeInt), size};
    l->runtime_symbol(l->memset_function, "memset", v, {parameters.data(), 3});
    return {.index = l->memset_function};
}

codegen::SymbolIndex CEmitter::nan_symbol(bool single)
{
    CEmitter *l = this;
    cc::AstQualifiedType text =
        l->pointer_to(cc::ast_builder_type_basic(cc::AstTypeUnsignedChar));
    uint32_t *slot = &l->nan_function;
    const char *name = "nan";
    int result = cc::AstTypeDouble;
    if (single) {
        slot = &l->nanf_function;
        name = "nanf";
        result = cc::AstTypeFloat;
    }
    l->runtime_symbol(*slot, name, cc::ast_builder_type_basic(result),
                      {&text, 1});
    return {.index = *slot};
}

bool CEmitter::machine_asm(const char *text, uint32_t outputs, bool input,
                           uint32_t *index)
{
    CEmitter *l = this;
    static const auto fixed =
        std::to_array<const char *const>({"=a", "=d", "=c"});
    cc::AstQualifiedType word = cc::ast_builder_type_basic(cc::AstTypeLong);
    std::array<cc::AstBuilderAsmOperand, 4> operands = {};
    uint32_t count = 0;
    for (; count < outputs && count < fixed.size(); count++) {
        operands[count].constraint = {.text = fixed[count], .length = 2};
        operands[count].type = word;
    }
    if (input) {
        operands[count].constraint = {.text = "r", .length = 1};
        operands[count].type = word;
        count++;
    }
    uint32_t made =
        cc::ast_builder_asm(l->c, {.text = text, .length = strlen(text)}, true,
                            false, true, operands.data(), outputs, count);
    *index = cc::ast_builder_ast(l->c)->nodes[made].a;
    return true;
}

bool CEmitter::thread_pointer_asm(uint32_t *index)
{
    CEmitter *l = this;
    const char *tmpl = "";
    auto target = cc::ast_builder_options(l->c)->target;
    if (target == pp::PpLinuxX8664)
        tmpl = "movq %%fs:0, %0";
    else if (target == pp::PpLinuxAarch64)
        tmpl = "mrs %0, TPIDR_EL0";
    if (!*tmpl)
        return false;
    cc::AstQualifiedType v = l->pointer_to(l->void_type);
    cc::AstBuilderAsmOperand output;
    output.constraint = {.text = "=r", .length = 2};
    output.type = v;
    uint32_t made =
        cc::ast_builder_asm(l->c, {.text = tmpl, .length = strlen(tmpl)}, false,
                            false, true, &output, 1, 1);
    *index = cc::ast_builder_ast(l->c)->nodes[made].a;
    return true;
}

bool CEmitter::plain_asm(const char *text, uint32_t inputs,
                         uint32_t vector_mask, uint32_t *index)
{
    CEmitter *l = this;
    std::array<cc::AstBuilderAsmOperand, 8> operands = {};
    cc::AstQualifiedType word = cc::ast_builder_type_basic(cc::AstTypeLong);
    cc::AstQualifiedType lanes = cc::ast_builder_type_vector(
        l->c, cc::ast_builder_type_basic(cc::AstTypeLongLong), 2);
    if (inputs + 1 > operands.size())
        return false;
    for (uint32_t k = 0; k <= inputs; k++) {
        operands[k].constraint = {.text = "r", .length = 1};
        operands[k].type = word;
        if (vector_mask >> k & 1)
            operands[k].type = lanes;
    }
    operands[0].constraint = {.text = "=r", .length = 2};
    uint32_t made =
        cc::ast_builder_asm(l->c, {.text = text, .length = strlen(text)}, true,
                            false, true, operands.data(), 1, inputs + 1);
    *index = cc::ast_builder_ast(l->c)->nodes[made].a;
    return true;
}

bool CEmitter::system_register_asm(const char *name, uint32_t *index)
{
    CEmitter *l = this;
    std::array<char, 96> tmpl = {};
    snprintf(tmpl.data(), tmpl.size(), "mrs %%0, %s", name);
    cc::AstBuilderAsmOperand output = {};
    output.constraint = {.text = "=r", .length = 2};
    output.type = cc::ast_builder_type_basic(cc::AstTypeLongLong);
    uint32_t made = cc::ast_builder_asm(
        l->c, {.text = tmpl.data(), .length = strlen(tmpl.data())}, true, false,
        true, &output, 1, 1);
    *index = cc::ast_builder_ast(l->c)->nodes[made].a;
    return true;
}

uint32_t CEmitter::noop_coroutine_function()
{
    if (!noop_coro_symbol) {
        static constexpr const char *name = "__NoopCoro_ResumeDestroy";
        noop_coro_symbol = local_function(name, strlen(name));
        cc::ast_builder_symbol_define(c, noop_coro_symbol);
    }
    return noop_coro_symbol;
}

bool CEmitter::noop_coroutine(uint32_t *frame, uint32_t *function)
{
    CEmitter *l = this;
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
        OwnedArray<CEmitter::TableEntry> entries;
        entries.resize(2);
        for (CEmitter::TableEntry &entry : entries)
            entry = {.symbol = *function};
        l->define_table(l->noop_frame, entries);
        cc::ast_builder_symbol_flags_add(l->c, l->noop_frame,
                                         cc::AstSymbolFlagUsed);
    }
    *frame = l->noop_frame;
    return true;
}

bool CEmitter::object_size(const SemanticNode &n, uint64_t *size)
{
    CEmitter *l = this;
    for (size_t i = l->object_sizes.size(); i-- > 0;)
        if (l->object_sizes[i].node == n)
            return cc::ast_builder_integer_value(l->c, l->object_sizes[i].made,
                                                 size);
    return false;
}

bool CEmitter::function_has_x86_feature(codegen::SymbolIndex function,
                                        const char *name)
{
    return cc::ast_builder_symbol_has_x86_feature(c, function.index, name);
}

bool CEmitter::may_inline(codegen::SymbolIndex callee,
                          codegen::SymbolIndex caller)
{
    return cc::ast_builder_x86_features_within(c, callee.index, caller.index);
}

int CEmitter::strict_flex_arrays()
{
    return cc::ast_builder_options(c)->strict_flex_arrays;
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

bool CEmitter::stencil(const SemanticNode &n, sema::Function e,
                       codegen::Stencil *out)
{
    CEmitter *l = this;
    const BuiltinOperands operands = builtin_operands(n);
    const Entity &f = l->analysis.entity_table[e];
    if (!f.name || operands.count > 32)
        return false;
    size_t length = 0;
    const char *name =
        l->tokens.files.identifiers.spelling(f.name - 1, &length);
    if (!memmem(name, length, "_ia32_", 6))
        return false;
    NodeList items = l->analysis.semantics.nodes(operands.first);
    OwnedArray<cc::AstBuilderOperand> arguments;
    for (uint32_t i = 0; i < operands.count; i++) {
        /* a constant is itself; another stands for the value by its type */
        const SemanticNode &x = l->node(items[i]);
        cc::AstBuilderOperand argument = {.type = l->type(x.type, n.at)};
        if (x.evaluation == Constness::Constant &&
            l->record(x.type).kind == Type::Kind::Fundamental) {
            argument.constant = true;
            argument.value = static_cast<int64_t>(x.value);
        }
        arguments.append(argument);
    }
    cc::AstQualifiedType result =
        ast_unqualified_type(l->type(l->record(f.type).operand, n.at));
    out->record = cc::ast_builder_x86_operands_call(
        l->c, name, length, result, arguments.data(), operands.count);
    if (*l->failure.what || !out->record)
        return false;
    out->op = ::codegen::x64_operator_of(l->c, out->record, l->direct_built);
    return ::codegen::x64_stencil_operands(l->c, out->record, &out->in_block);
}

bool CEmitter::generic_stencil(const SemanticNode &n, codegen::Stencil *out)
{
    CEmitter *l = this;
    const BuiltinOperands operands = builtin_operands(n);
    /* (x86-64's lane bodies and stencils: other targets build the builtin
       themselves, and x86_generic_build reports an error there) */
    if (cc::ast_builder_options(l->c)->target != pp::PpLinuxX8664 ||
        operands.count > 3 || n.op < 15)
        return false;
    NodeList items = l->analysis.semantics.nodes(operands.first);
    std::array<cc::AstBuilderOperand, 3> arguments = {};
    for (uint32_t i = 0; i < operands.count; i++) {
        /* (a value stands for itself by its type) */
        arguments[i].type = l->type(l->node(items[i]).type, n.at);
    }
    out->record = cc::ast_builder_x86_generic_operands(
        l->c, SemanticAnalysis::x86_generic_builtin(n.op), arguments.data(),
        operands.count);
    if (*l->failure.what || !out->record)
        return false;
    out->op = ::codegen::x64_operator_of(l->c, out->record, l->direct_built);
    return ::codegen::x64_stencil_operands(l->c, out->record, &out->in_block);
}

bool CEmitter::thread_access(sema::Declared e, codegen::ThreadAccess *out)
{
    CEmitter *l = this;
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
    out->model =
        l->thread_model(!defined_elsewhere(e) ||
                        x.linkage_of_name == Entity::Linkage::Internal);
    return true;
}

/* the next object of static storage of owner's initialization, made when
   the direct builder asks for it: _ZGR<owner>_<n>, and for an array with
   destructors the function that destroys its elements */
bool CEmitter::static_temporary(sema::Declared owner, SemanticIndex n,
                                bool backing, uint32_t taken,
                                codegen::StaticTemporary *out)
{
    CEmitter *l = this;
    for (const MadeStaticTemporary &seen : made_static_temporaries)
        if (seen.owner == owner && seen.taken == taken) {
            *out = seen.made;
            return true;
        }
    const SemanticNode &x = l->node(n);
    Optional<sema::Declared> outer_owner = l->static_owner;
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
        cc::ast_builder_symbol_define(l->c, destroyer);
        l->pending_destroyers.append(
            {.function = destroyer,
             .object = s,
             .type = x.type,
             .at = x.at,
             .per_thread = l->analysis.entity_table[owner].c11_thread_local});
    }
    *out = {.symbol = s, .destroyer = destroyer};
    made_static_temporaries.append(
        {.owner = owner, .taken = taken, .made = *out});
    return true;
}

bool CEmitter::static_guard(sema::Declared e, codegen::StaticGuard *out)
{
    CEmitter *l = this;
    for (size_t i = 0; i < l->guarded_entities.size(); i++)
        if (l->guarded_entities[i] == e) {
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

bool CEmitter::dynamic_cast_symbols(TypeIndex source, TypeIndex target,
                                    uint32_t *source_info,
                                    uint32_t *target_info, uint32_t *function,
                                    uint32_t *bad_cast)
{
    CEmitter *l = this;
    *source_info = l->typeinfo(source, TokenIndex());
    *target_info = l->typeinfo(target, TokenIndex());
    if (!*source_info || !*target_info)
        return false;
    cc::ast_builder_symbol_flags_add(l->c, *source_info, cc::AstSymbolFlagUsed);
    cc::ast_builder_symbol_flags_add(l->c, *target_info, cc::AstSymbolFlagUsed);
    cc::AstQualifiedType vp = l->pointer_to(l->void_type);
    cc::AstQualifiedType ptrdiff = cc::ast_builder_type_basic(cc::AstTypeLong);
    std::array<cc::AstQualifiedType, 4> parameters = {vp, vp, vp, ptrdiff};
    l->runtime_symbol(l->cxa_dynamic_cast, "__dynamic_cast", vp,
                      {parameters.data(), 4});
    *function = l->cxa_dynamic_cast;
    /* [expr.dynamic.cast]/9 */
    l->runtime_symbol(l->cxa_bad_cast, "__cxa_bad_cast", l->void_type);
    *bad_cast = l->cxa_bad_cast;
    return *function != 0 && *bad_cast != 0;
}

uint32_t CEmitter::string_of(SemanticIndex node)
{
    CEmitter *l = this;
    const SemanticNode &n = l->node(node);
    StringLiteralData data;
    if (n.kind == SemanticNode::Kind::PredefinedName)
        predefined_name_data(n, data);
    else
        string_literal_data(n, data);
    /* the code generator's reference of kind 1, a string
       (CodegenReferenceString, codegen-internal.h) */
    return (1U << 28) | cc::ast_builder_string_data(l->c, data.bytes.data(),
                                                    data.count, data.size,
                                                    data.kind);
}

bool CEmitter::source_location(const SemanticNode &n, TokenIndex at,
                               Optional<sema::Function> function,
                               codegen::SourceLocationValue *out)
{
    CEmitter *l = this;
    TokenIndex outer_at = l->call_site_at;
    Optional<sema::Declared> outer_function = l->call_site_function;
    l->call_site_at = at;
    l->call_site_function =
        analysis.declared_or_none(analysis.index_of(function));
    l->location_reference = 0;
    uint32_t made = l->source_location(n);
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

bool CEmitter::integer_value(SemanticIndex node, uint64_t *value)
{
    CEmitter *l = this;
    /* [expr.const]: the node's value as the analysis evaluates it (not
       manifestly constant-evaluated: std::is_constant_evaluated() is
       false), where it is no constant expression nothing folds */
    return l->evaluator.integer_constant(node, *value);
}

codegen::SymbolIndex CEmitter::base_symbol_of(sema::Function e)
{
    CEmitter *l = this;
    uint32_t s = l->symbol(e, TokenIndex(), 2);
    if (s)
        cc::ast_builder_symbol_flags_add(l->c, s, cc::AstSymbolFlagUsed);
    return {.index = s};
}

codegen::SymbolIndex CEmitter::vtt_symbol_of(sema::Class k)
{
    return {.index = this->vtt(k, TokenIndex())};
}

bool CEmitter::sub_vtt(sema::Class k, sema::Base b, uint32_t *index)
{
    return this->base_sub_vtt(k, b, *index);
}

uint32_t CEmitter::vtt_group(sema::Class k, uint32_t group)
{
    return this->vtt_group_index(k, group);
}

codegen::SymbolIndex CEmitter::address_point(sema::Class k, uint32_t group,
                                             int64_t *offset)
{
    CEmitter *l = this;
    uint32_t s = l->vtable(k, TokenIndex());
    if (!s)
        return {};
    TableSpec t;
    t.k = k;
    t.layout = t.k;
    TableShape sh;
    l->vtable_layout.table_shape(t, sh);
    cc::ast_builder_symbol_flags_add(l->c, s, cc::AstSymbolFlagUsed);
    *offset = static_cast<int64_t>(sh.points[group]) * 8;
    return {.index = s};
}

bool CEmitter::direct_function(EntityIndex e, uint32_t s, TokenIndex at,
                               int variant, const codegen::Synthesis &made)
{
    bool built = direct_function_built(e, s, at, variant, made);
    while (!pending_destroyers.empty()) {
        PendingDestroyer d = pending_destroyers.back();
        pending_destroyers.resize(pending_destroyers.size() - 1);
        if (!direct_destroy_array(d.function, d.object, d.type, d.at,
                                  d.per_thread))
            built = false;
    }
    if (!vcall_thunk_definitions())
        built = false;
    return built;
}

bool CEmitter::direct_function_built(EntityIndex e, uint32_t s, TokenIndex at,
                                     int variant,
                                     const codegen::Synthesis &made)
{
    const cc::Options *o = cc::ast_builder_options(c);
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
            analysis.declared_or_none(e),
            "a target other than arm64, x86-64 and Windows x64, Apple arm64",
            at);
    ::codegen::gen::NamedBlocks named_blocks;
    codegen::FunctionRequest request{.analysis = analysis,
                                     .constants = constants,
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
    request.microsoft_abi = tokens.files.behavior.microsoft_abi;
    request.popcount = cc::ast_builder_has_popcount(c, s);
    request.vector_bytes = cc::ast_builder_vector_bytes(c, s);
    request.integer_vector_bytes = cc::ast_builder_integer_vector_bytes(c, s);
    request.byte_shuffle = cc::ast_builder_has_byte_shuffle(c, s);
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
    request.static_temporaries = true;
    request.global_guard = made.kind == codegen::Synthesis::Kind::Initialize;
    if (e) {
        /* [basic.start.main]/1: main in the global namespace */
        OwnedBuffer name;
        spelling(e, name);
        EntityIndex around = analysis.entity_table[e].enclosing;
        request.is_main =
            name.size() == 4 && !memcmp(name.data(), "main", 4) &&
            (!around || analysis.entity_table[around].enclosing.is_global());
    }
    vir::Function f{};
    const char *why = "";
    if (codegen::build_function(request, &f, &why)) {
        cc::ast_builder_prebuilt_functions(c, target)->add(s, &f, named_blocks);
        /* (the calls that the emitter does not make in place itself, those
           of constructors and destructors among them, are VIR's inliner's) */
        if (names_always_inline)
            cc::ast_builder_prebuilt_functions(c, target)->always_inline_note();
        return true;
    }
    return direct_declined(analysis.declared_or_none(e), why, at);
}

bool CEmitter::function_definition_or_drop(sema::Declared e)
{
    switch (definition_policy(e)) {
    case DefinitionPolicy::None:
        return true;
    case DefinitionPolicy::Always:
        return function_definition(e);
    case DefinitionPolicy::WhenUsed:
        break;
    }
    /* (dropped already: lowering it again would find the same failure, now
       that its own attempt marked it used) */
    for (const DroppedFunction &d : dropped_functions)
        if (d.entity == e)
            return true;
    /* (a use lowered before this definition: its symbol is called) */
    bool used = worklist.used(e);
    if (!used && !lowering_waiting && definition_waits_for_use(e)) {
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
    in_function = false;
    defining_symbol = 0;
    return true;
}

bool CEmitter::function_definition(sema::Declared e)
{
    const Entity &x = analysis.entity_table[e];
    const SemanticNode &body = node(x.definition);
    /* a definition whose analysis failed (a specialization asked for by an
       exception specification that was never needed) has no body to lower */
    if (body.kind != SemanticNode::Kind::FunctionBody)
        return fail("a function whose definition was not analysed", body.at);
    /* [ext.clang] a function in several target_version versions: its
       resolver (an ifunc) and the versions' symbols are not made */
    for (sema::Function f : analysis.multiversioned_functions)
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
            analysis.explicitly_instantiated(analysis.declared_of(e)) !=
                EntityDetails::InstantiationKind::Definition) {
            /* [abi:vague-inline]: made where called (complete_variants) */
            worklist.queue_variant(e);
        } else if (!complete_variant(e)) {
            return false;
        }
        if (x.virtual_ && !thunk_definitions(analysis.function_of(e), body.at))
            return false;
        return !(x.virtual_ && x.special == Entity::SpecialMember::Destructor &&
                 !deleting_destructor(e, body.at, true));
    }
    uint32_t s = symbol(e, body.at);
    if (!s || !definition_body(e, s, 0))
        return false;
    if (x.virtual_ && !thunk_definitions(analysis.function_of(e), body.at))
        return false;
    if (x.virtual_ && x.special == Entity::SpecialMember::Destructor &&
        !deleting_destructor(e, body.at, true))
        return false;
    /* (an explicit instantiation's is called from other units, as one not
       inline) */
    /* (an explicit instantiation of a member of a class with internal
       linkage is no other unit's: a local symbol, made where called as
       any inline one, with no COMDAT group) */
    if (x.special == Entity::SpecialMember::None ||
        (x.inline_ &&
         (analysis.explicitly_instantiated(analysis.declared_of(e)) !=
              EntityDetails::InstantiationKind::Definition ||
          symbol_linkage_of(e).storage == SymbolStorage::Local)))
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
        if (abi().symbol(e, base_name.get(), 2, why.get()) &&
            abi().symbol(e, group_name.get(), 5, why.get())) {
            cc::ast_builder_symbol_alias(c, complete, base_name.data(),
                                         base_name.size());
            if (analysis.explicitly_instantiated(analysis.declared_of(e)) ==
                EntityDetails::InstantiationKind::Definition)
                cc::ast_builder_symbol_comdat(c, s, group_name.data(),
                                              group_name.size());
            cc::ast_builder_symbol_flags_add(c, s, cc::AstSymbolFlagUsed);
            return true;
        }
    }
    /* no alias (Apple, Windows): the complete object variant is built from
       the same body, as clang does without constructor aliases */
    cc::ast_builder_symbol_flags_add(c, s, cc::AstSymbolFlagUsed);
    cc::ast_builder_symbol_define_as(c, complete, s);
    return direct_function(e, complete, body.at, 0);
}

/* [basic.start.static]/2: the object as bytes (raw-object.h), its relocations'
   symbols made here: false for one initialized at run time */
bool CEmitter::raw_object(uint32_t s, QualifiedType object,
                          SemanticIndex definition, EntityIndex variable)
{
    ScopedValue<Optional<sema::Declared>> owner(static_owner,
                                                analysis.declared_of(variable));
    ScopedValue<uint32_t> named(static_temporaries, 0u);
    return raw_data(s, object, definition, variable);
}

/* ... the variable's object, or a temporary of its initializer */
bool CEmitter::raw_data(uint32_t s, QualifiedType object,
                        SemanticIndex definition, EntityIndex variable)
{
    RawObject raw;
    return constants.build(object, definition, variable, raw) &&
           raw_data_set(s, raw);
}

/* the symbol s holds the object raw: its bytes and the symbols its
   relocations name */
bool CEmitter::raw_data_set(uint32_t s, const RawObject &raw)
{
    if (raw.zero)
        return true;
    OwnedArray<cc::RawRelocation> relocations;
    for (const RawObjectRelocation &r : raw.relocations) {
        uint32_t sym = 0;
        int64_t extra_addend = 0;
        if (r.target.kind == RawObjectTarget::Kind::VirtualTable) {
            sym = vtable(analysis.class_of(r.target.entity), r.target.at);
            if (!sym)
                return false;
            cc::ast_builder_symbol_flags_add(c, sym, cc::AstSymbolFlagUsed);
        } else if (r.target.kind == RawObjectTarget::Kind::StringLiteral) {
            StringLiteralData data;
            string_literal_data(node(r.target.literal), data);
            sym = cc::ast_reference_string(cc::ast_builder_string_data(
                c, data.bytes.data(), data.count, data.size, data.kind));
        } else if (r.target.kind == RawObjectTarget::Kind::Label) {
            /* [ext:gnu_labels_as_values]: &&label */
            sym = label_address(
                static_cast<uint32_t>(node(r.target.literal).value));
        } else if (r.target.kind == RawObjectTarget::Kind::SourceLocation) {
            location_reference = 0;
            if (!source_location(node(r.target.literal)))
                return false;
            sym = location_reference;
        } else if (r.target.kind == RawObjectTarget::Kind::ExtendedTemporary) {
            EntityIndex owner = r.target.entity;
            /* (a member of the temporary: its offset is part of the address) */
            DataAddress made = extended_temporary_data(
                analysis.declared_of(owner),
                analysis.entity_table[owner].definition);
            if (!made.symbol)
                return false;
            sym = made.symbol;
            extra_addend = made.addend;
        } else if (r.target.kind == RawObjectTarget::Kind::MemberTemporary) {
            sym = member_temporary_data(r.target.literal);
            if (!sym)
                return false;
        } else if (r.target.kind == RawObjectTarget::Kind::VcallThunk) {
            sym =
                vcall_thunk(analysis.function_of(r.target.entity), r.target.at);
            if (!sym)
                return false;
        } else if (r.target.kind == RawObjectTarget::Kind::Function) {
            sym = symbol(analysis.declared_of(r.target.entity), r.target.at);
            if (!sym)
                return false;
            cc::ast_builder_symbol_flags_add(c, sym, cc::AstSymbolFlagUsed);
        } else {
            sym = symbol(analysis.declared_of(r.target.entity), r.target.at);
            if (!sym)
                return false;
            cc::ast_builder_symbol_flags_add(
                c, sym, cc::AstSymbolFlagUsed | cc::AstSymbolFlagAddressTaken);
        }
        relocations.append({.offset = r.offset,
                            .reference = sym,
                            .addend = r.addend + extra_addend,
                            .size = r.size});
    }
    cc::ast_builder_symbol_raw_data(c, s, raw.bytes.data(), raw.bytes.size(),
                                    relocations.data(), relocations.size());
    return true;
}

/* [impl.clang] whether the initialization of e is left out: clang emits
   a variable of internal linkage where it is used, so one nothing names
   whose initializer has no side effect (names, constants, arithmetic of
   non-volatile objects) has no code, and its initializer is no use of
   what it reads */
bool CEmitter::initialization_unneeded(EntityIndex e, SemanticIndex init)
{
    const Entity &x = analysis.entity_table[e];
    if (x.linkage_of_name != Entity::Linkage::Internal || x.automatic ||
        x.c11_thread_local || x.cxx_thread_local || x.inline_ ||
        (x.gnu_flags & GnuFlag::Used) || e.index() >= named_entities.size() ||
        named_entities[e] == 1)
        return false;
    Type::Kind kind = analysis.type_table[x.type.unqualified()].kind;
    if (kind != Type::Kind::Fundamental && kind != Type::Kind::Pointer)
        return false;
    if ((x.type.cv() & cv_volatile) != cv_none)
        return false;
    return initializer_pure(init);
}

bool CEmitter::initializer_pure(SemanticIndex i)
{
    const SemanticNode &n = analysis.semantics[i];
    if ((n.type.cv() & cv_volatile) != cv_none)
        return false;
    switch (n.kind) {
    case SemanticNode::Kind::Constant:
    case SemanticNode::Kind::Entity:
        return true;
    case SemanticNode::Kind::Conversion:
        return initializer_pure(
            n.as<SemanticNode::Kind::Conversion>().operand());
    case SemanticNode::Kind::Binary:
        return initializer_pure(n.as<SemanticNode::Kind::Binary>().left()) &&
               initializer_pure(n.as<SemanticNode::Kind::Binary>().right());
    default:
        return false;
    }
}

bool CEmitter::variable_definition(sema::Declared e)
{
    const Entity &x = analysis.entity_table[e];
    uint32_t s = symbol(e, {});
    if (!s)
        return false;
    if (!static_zero_initialization(e, s, {}))
        return false;
    QualifiedType object;
    Optional<sema::Function> destructor = element_destructor(x.type, object);
    /* [impl.clang] no_destroy: no registration of the destructor */
    if (x.gnu_flags.has(GnuFlag::NoDestroy))
        destructor = {};
    analysis.warn_static_storage(
        e, x.definition && !constants.static_initialized(e, x.definition),
        destructor.has_value());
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
    if (x.wide_value || x.long_double_value) {
        /* [basic.start.static]/2: constant-initialized with a 128-bit
           value the evaluator found (semantic_analysis::wide_variables) */
        common::UInt128 value =
            analysis.wide_variable_value(analysis.variable_of(e));
        /* its bytes, as the target stores them */
        std::array<uint8_t, 16> bytes = {};
        if (x.long_double_value && analysis.long_double_fraction_bits() == 63) {
            /* x87's 10 bytes of the binary128 bits held */
            common::softfloat_to_x87(value, bytes.data());
        } else {
            for (uint32_t i = 0; i < 16; i++)
                bytes[i] = static_cast<uint8_t>(value >> (8 * i));
        }
        uint64_t size = analysis.size_of_type(x.type);
        if (size > bytes.size())
            return fail("a constant wider than 128 bits",
                        node(x.definition).at);
        cc::ast_builder_symbol_raw_data(c, s, bytes.data(),
                                        static_cast<uint32_t>(size));
        cc::ast_builder_symbol_flags_add(c, s, cc::AstSymbolFlagDefined);
        if (exports_thread_wrapper(e))
            return thread_entry(e, TokenIndex()) != SIZE_MAX;
        return true;
    }
    if (x.definition && !x.c11_thread_local &&
        constants.constant_extended_temporary(e)) {
        DataAddress target = extended_temporary_data(e, x.definition);
        if (!target.symbol)
            return false;
        /* the reference's value: that address, a pointer's bytes */
        OwnedArray<uint8_t> pointer;
        pointer.resize(analysis.pointer_size());
        for (uint8_t &b : pointer)
            b = 0;
        cc::RawRelocation relocation = {
            .offset = 0,
            .reference = target.symbol,
            .addend = target.addend,
            .size = static_cast<uint8_t>(analysis.pointer_size())};
        cc::ast_builder_symbol_raw_data(c, s, pointer.data(), pointer.size(),
                                        &relocation, 1);
        cc::ast_builder_symbol_flags_add(c, s, cc::AstSymbolFlagDefined);
        return true;
    }
    if (x.definition) {
        /* [basic.start.static]/2: constant initialization; anything else is
           dynamic initialization, which needs code before main */
        bool constant = raw_object(s, x.type, x.definition, e);
        if (*failure.what)
            return false;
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
                return thread_initializer(e);
            }
            if (!destructor && initialization_unneeded(e, x.definition))
                return true;
            return global_initializer(e, false);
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
bool CEmitter::explicit_instantiations_complete()
{
    /* an unsupported body is one of body_failures: with none, no entity of
       the table (a shared prefix's are tens of thousands) need be read */
    if (analysis.body_failures.empty())
        return true;
    for (EntityIndex f{1u}; f.index() < analysis.entity_table.size(); f++) {
        const Entity &x = analysis.entity_table[f];
        if (x.kind != Entity::Kind::Function || !x.details().unsupported_body ||
            x.deleted ||
            analysis.explicitly_instantiated(analysis.declared_of(f)) !=
                EntityDetails::InstantiationKind::Definition)
            continue;
        /* (the refusal a use of it would report) */
        if (!symbol(analysis.declared_of(f), TokenIndex{}))
            return false;
    }
    return true;
}

/* whether function type t returns or takes by value, reference or pointer
   a specialization the analysis never defined or declared as a class */
bool CEmitter::names_unanalysed_class(QualifiedType t) const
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

bool CEmitter::translation_unit()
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
        if (x.automatic || enclosing_function(analysis.index_of(d.entity)))
            continue;
        /* with a prefix: a prefix's declaration with no
           definition gets its symbol where it is used, not in every
           translation unit */
        if (analysis.index_of(d.entity).index() < analysis.prefix_entities &&
            analysis.prefix_lazy)
            continue;
        if (!x.enclosing.is_global() &&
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
            bool mangled = abi().symbol(d.entity.value(), probe.get(), 0);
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
        bool made =
            symbol(analysis.declared_of(analysis.index_of(d.entity)), {});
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
        while (defining_name.size() <= analysis.index_of(d.entity).index())
            defining_name.append(UINT32_MAX);
        defining_name[analysis.index_of(d.entity)] = i;
    }
    /* the thread wrappers a function built without a C body asks for,
       made before any function */
    /* ([basic.stc.thread], clang: an external declaration nothing names
           has no wrapper) */
    OwnedArray<uint8_t, EntityIndex> &named = named_entities;
    named.resize(analysis.entity_table.size());
    for (uint8_t &flag : named)
        flag = 0;
    /* [impl.clang] a node that is no operand of another is the root of an
       expression or a definition; the operand of an unevaluated sizeof,
       decltype or noexcept is one no root reaches, and names nothing the
       code uses (named_entities) */
    OwnedArray<uint8_t, SemanticIndex> operand;
    operand.resize(analysis.semantics.size());
    for (uint8_t &flag : operand)
        flag = 0;
    for (SemanticIndex i(1u); analysis.semantics.contains(i); i++) {
        const SemanticNode &x = analysis.semantics[i];
        for (SemanticIndex child : x.children())
            if (analysis.semantics.contains(child))
                operand[child] = 1;
        if (x.list_count()) {
            CheckedSpan<const uint32_t> items =
                analysis.semantics.items(x.list_first());
            for (uint32_t k = 0; k < x.list_count() && k < items.size(); k++)
                if (analysis.semantics.contains(SemanticIndex(items[k])))
                    operand[SemanticIndex(items[k])] = 1;
        }
    }
    for (SemanticIndex i(1u); analysis.semantics.contains(i); i++) {
        const SemanticNode &x = analysis.semantics[i];
        if (x.kind != SemanticNode::Kind::Entity)
            continue;
        Optional<sema::Declared> mentioned = x.declared_or_none_a();
        if (!mentioned)
            continue;
        if (operand[i])
            named[*mentioned] = 1;
        else if (named[*mentioned] == 0)
            named[*mentioned] = 2;
    }
    for (EntityIndex k{1u}; analysis.thread_locals_declared &&
                            k.index() < analysis.entity_table.size();
         k++) {
        const Entity &t = analysis.entity_table[k];
        if (t.kind == Entity::Kind::Variable && t.c11_thread_local &&
            !t.automatic && (t.defined || named[k]) &&
            needs_thread_wrapper(analysis.declared_of(k)) &&
            thread_entry(analysis.declared_of(k), TokenIndex()) == SIZE_MAX)
            return false;
    }
    /* by entity: those of declared_names seen */
    OwnedArray<uint8_t, EntityIndex> done;
    for (uint32_t i = 0; i < analysis.declared_names.size(); i++) {
        const DeclaredName &d = analysis.declared_names[i];
        if (!d.entity)
            continue;
        if (analysis.index_of(d.entity).index() < defining_name.size() &&
            defining_name[analysis.index_of(d.entity)] != UINT32_MAX &&
            defining_name[analysis.index_of(d.entity)] != i)
            continue;
        const Entity &x = analysis.entity_table[d.entity];
        /* a deleted function has no code ([dcl.fct.def.delete]) */
        if (!x.defined || x.automatic ||
            enclosing_function(analysis.index_of(d.entity)) || x.deleted)
            continue;
        if (!x.enclosing.is_global() &&
            analysis.entity_table[x.enclosing].kind == Entity::Kind::None)
            continue;
        while (done.size() <= analysis.index_of(d.entity).index())
            done.append(0);
        if (done[analysis.index_of(d.entity)])
            continue;
        /* [temp.explicit]/11: an explicit instantiation declaration's
           specialization is defined in another translation unit (clang
           emits none, not even an inline one) */
        if (analysis.explicitly_instantiated(
                analysis.declared_of(analysis.index_of(d.entity))) ==
            EntityDetails::InstantiationKind::Declaration)
            continue;
        done[analysis.index_of(d.entity)] = 1;
        if (x.kind == Entity::Kind::Function) {
            if (!function_definition_or_drop(
                    analysis.declared_of(analysis.index_of(d.entity))))
                return false;
        } else if (x.kind == Entity::Kind::Variable) {
            EntityIndex e = analysis.index_of(d.entity);
            if (definition_policy(e) == DefinitionPolicy::WhenUsed &&
                !worklist.used(e)) {
                while (waiting_places.size() <= e.index())
                    waiting_places.append(0);
                waiting_places[e] = i;
                worklist.wait(e);
                continue;
            }
            variable_place = i;
            if (!variable_definition(analysis.declared_of(e)))
                return false;
        }
    }
    /* (after every definition, whose initializers it calls) */
    if (!thread_initialization())
        return false;
    /* [abi:vague-vtable]: the virtual table of each class whose key
       function this translation unit defines */
    for (EntityIndex k{1u}; k.index() < analysis.dynamic_marks.size(); k++) {
        /* (a byte per entity: most are no dynamic class) */
        if (!analysis.dynamic_marks[k])
            continue;
        Optional<sema::Class> klass = analysis.as_class(k);
        if (!klass)
            continue;
        Optional<const DynamicClass &> d = analysis.dynamic_of(klass.value());
        if (d && d->key_function &&
            analysis.entity_table[d->key_function].defined &&
            !vtable(klass.value(), {}))
            return false;
        /* [temp.explicit]/10, [impl.clang]: an explicit instantiation
           definition of a polymorphic class emits its virtual table, though
           none of the members it defines (all excluded from explicit
           instantiation, libc++'s _LIBCPP_HIDE_FROM_ABI ones) uses it */
        if (d && analysis.entity_table[k].details().explicitly_instantiated ==
                     EntityDetails::InstantiationKind::Definition) {
            uint32_t table = vtable(klass.value(), {});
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
        const Optional<sema::Function> made = analysis.as_function(d.entity);
        bool friend_ = made && made->defined_by_friend();
        if (!x.defined && !friend_)
            continue;
        if (x.kind != Entity::Kind::Function ||
            (!friend_ && (x.enclosing.is_global() ||
                          analysis.entity_table[x.enclosing].kind !=
                              Entity::Kind::ClassType)))
            continue;
        if (analysis.explicitly_instantiated(analysis.declared_of(d.entity)) ==
            EntityDetails::InstantiationKind::Declaration)
            continue;
        if (!function_definition_or_drop(analysis.declared_of(d.entity)))
            return false;
    }
    /* a complete object variant uses virtual tables, and so functions that
       wait for a use, which may use further variants */
    for (bool again = true; again;) {
        if (!lower_waiting() || !complete_variants())
            return false;
        again = worklist.waiting_used();
    }
    /* (every variable that has an initialization is defined now) */
    if (!initializers.empty() && !dynamic_initialization())
        return false;
    /* (not while a function that takes the handle is being built) */
    if (noop_coro_symbol &&
        !direct_function(EntityIndex(), noop_coro_symbol, TokenIndex(), 0,
                         {.kind = codegen::Synthesis::Kind::Calls}))
        return false;
    if (!*failure.what)
        non_throwing_inference();
    return !*failure.what;
}

void CEmitter::note_call_may_throw(Optional<sema::Function> callee,
                                   QualifiedType function_type)
{
    if (record(function_type).non_throwing)
        return;
    if (callee &&
        analysis.entity_table[callee.value()].kind == Entity::Kind::Function)
        throwing_callees.append(callee.value());
    else
        body_may_throw = true;
}

void CEmitter::non_throwing_inference()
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

/* the waiting functions and variables a lowered definition uses, until none
   is left that one uses; the others have no code */
bool CEmitter::lower_waiting()
{
    ScopedValue<bool> waiting(lowering_waiting, true);
    return worklist.drain_waiting([&](EntityIndex e) {
        if (analysis.entity_table[e].kind == Entity::Kind::Variable) {
            variable_place = waiting_places[e];
            return variable_definition(analysis.declared_of(e));
        }
        return function_definition_or_drop(analysis.declared_of(e));
    });
}

} // namespace cplusplus::emission

namespace cplusplus
{

using emission::CEmitter;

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

bool emit_translation_unit(SemanticAnalysis &analysis, TokenStream &tokens,
                           cc::Context *c, int target, LoweringFailure &why,
                           const char *main_path, bool rtti,
                           bool inlines_hidden, int default_visibility)
{
    CEmitter lowering(analysis, tokens, c, target, main_path, rtti,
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
