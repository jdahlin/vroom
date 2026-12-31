/* vcc front end: x86 SSE and pcmpstr builtins in ordinary vector lanes; see builtin-table.c for where a builtin's other facts live */
module;

#include <array>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <string_view>

module cc;

import :internal;

extern "C++" {

namespace cc
{

uint32_t builtin_x86_addcarry_build(Context *c, const Builtin *b,
                                    const IdList *args, uint32_t loc)
{
    std::array<uint32_t, 4> saved;
    uint32_t pre = 0;
    uint32_t assign = 0;

    if (!target_is_x86_64(c)) {
        report_error(c, loc, "builtin '%s' requires an x86-64 target", b->name);
        return node_error_new(c, loc);
    }
    if (args->size() != 4) {
        builtin_arity_check(c, loc, 4, args);
        return node_error_new(c, loc);
    }
    for (unsigned i = 0; i < 4; ++i) {
        c->cv_arg = i;
        c->cv_callee = loc;
        uint32_t arg =
            conversion_apply_as(c, conversion_decay(c, (*args)[i]),
                                builtin_signature_type(c, b->sig[i + 1]),
                                ConversionContext::Argument, loc);
        if (node_is_error(c, arg))
            return node_error_new(c, loc);
        saved[i] = lowering_save(c, arg, &assign);
        pre = lowering_sequence(c, pre, assign);
    }

    /* Add the two words and then the normalized carry byte. Either
       addition can overflow. Compute the carry before storing the result
       through a pointer that can alias an input. */
    uint32_t carry_in =
        conversion_apply(c, saved[0], type_basic(AstTypeKind::Bool));
    uint32_t first =
        binary_build(c, lex::LexTokenPlus, saved[1], saved[2], loc);
    first = lowering_save(c, first, &assign);
    pre = lowering_sequence(c, pre, assign);
    uint32_t sum = binary_build(c, lex::LexTokenPlus, first, carry_in, loc);
    sum = lowering_save(c, sum, &assign);
    pre = lowering_sequence(c, pre, assign);
    uint32_t carry_first =
        binary_build(c, lex::LexTokenLess, first, saved[1], loc);
    uint32_t carry_second = binary_build(c, lex::LexTokenLess, sum, first, loc);
    uint32_t carry =
        binary_build(c, lex::LexTokenPipe, carry_first, carry_second, loc);
    carry = lowering_save(
        c, conversion_apply(c, carry, type_basic(AstTypeKind::UnsignedChar)),
        &assign);
    pre = lowering_sequence(c, pre, assign);
    uint32_t store = assignment_build(c, 0, dereference_build(c, saved[3], loc),
                                      node_rvalue(c, sum), loc);
    return lowering_sequence(
        c, pre, lowering_sequence(c, store, node_rvalue(c, carry)));
}

/* a builtin of frontend/x86-instructions.h: the node keeps its arguments and
   its row; code generation checks the feature and emits the instruction */
uint32_t builtin_x86_instruction_build(Context *c, const Builtin *b,
                                       IdList *args, AstQualifiedType rt,
                                       uint32_t loc)
{
    unsigned row = 0;
    auto count = static_cast<unsigned>(frontend::x86_instructions.size());

    while (row < count && strcmp(frontend::x86_instructions[row].name, b->name))
        row++;
    if (!target_is_x86_64(c)) {
        report_error(c, loc, "builtin '%s' requires an x86-64 target", b->name);
        return node_error_new(c, loc);
    }
    /* one instruction without a row (the registry declares them beside the
       table): an asm body, as the header's intrinsic */
    if (row == count) {
        uint32_t body = x86_header_call_build(c, b->name, strlen(b->name),
                                              args->data(), args->size(), loc);

        if (body)
            return body;
    }
    if (row == count ||
        args->size() + 1 != strlen(frontend::x86_instructions[row].signature))
        return node_error_new(c, loc);
    id_list_append(args,
                   node_integer_new(c, row, type_basic(AstTypeKind::Int), loc));
    return builtin_node_new(c, BuiltinId::X86Instruction, rt, loc, args);
}

/* a builtin of frontend/wasm-builtins.h: likewise */
uint32_t builtin_wasm_build(Context *c, const Builtin *b, IdList *args,
                            AstQualifiedType rt, uint32_t loc)
{
    const frontend::WasmBuiltin *row = frontend::wasm_builtin_named(b->name);

    if (!pp::target_is_wasm(c->o->target)) {
        report_error(c, loc, "builtin '%s' requires a WebAssembly target",
                     b->name);
        return node_error_new(c, loc);
    }
    id_list_append(args,
                   node_integer_new(c, row - frontend::wasm_builtins.data(),
                                    type_basic(AstTypeKind::Int), loc));
    return builtin_node_new(c, BuiltinId::Wasm, rt, loc, args);
}

/* __builtin_wasm_test_function_pointer_signature(F), with clang's checks */
uint32_t builtin_wasm_function_test_build(Context *c, IdList *args,
                                          AstQualifiedType rt, uint32_t loc)
{
    if (!pp::target_is_wasm(c->o->target)) {
        report_error(c, loc, "builtin '%s' requires a WebAssembly target",
                     "__builtin_wasm_test_function_pointer_signature");
        return node_error_new(c, loc);
    }
    if (!(c->o->wasm_features & ::wasm::FeatureGc)) {
        report_error(
            c, loc,
            "'__builtin_wasm_test_function_pointer_signature' needs target "
            "feature gc");
        return node_error_new(c, loc);
    }
    if (args->size() != 1) {
        const char *amount = "many";
        if (args->empty())
            amount = "few";
        report_error(c, loc,
                     "too %s arguments to function call, expected 1, "
                     "have %u",
                     amount, static_cast<unsigned>(args->size()));
        return node_error_new(c, loc);
    }
    const AstQualifiedType type = node_at(c, (*args)[0])->ty;
    if (type_kind(c, type) != AstTypeKind::Pointer ||
        type_kind(c, type_at(c, type)->base) != AstTypeKind::Function) {
        report_error(c, loc,
                     "used type '%s' where function pointer is required",
                     tyname(c, type));
        return node_error_new(c, loc);
    }
    return builtin_node_new(c, BuiltinId::WasmFunctionTest, rt, loc, args);
}

/* a builtin's node nothing after which is reached */
bool builtin_is_noreturn(const Context *c, const Node *x)
{
    if (x->builtin_id() == BuiltinId::Wasm) {
        const uint32_t row = c->lists[x->b + x->c - 1];
        return frontend::wasm_builtins[static_cast<size_t>(
                                           c->ipool[node_at(c, row)->a])]
                   .form == frontend::WasmBuiltinForm::Throw;
    }
    return x->builtin_id() == BuiltinId::Unreachable ||
           x->builtin_id() == BuiltinId::Trap;
}

/* __builtin_cpu_supports, __builtin_cpu_is and __builtin_cpu_init: as
   clang, reads of the tables the C runtime fills (frontend/cplusplus/c/cpu-supports.h) */
bool ast_builder_x86_cpu_query(const char *name, bool is, AstCpuQuery *out)
{
    const X86CpuQuery *entry = x86_cpu_query(name, is);
    if (!entry)
        return false;
    *out = {.table = entry->table, .word = entry->word, .value = entry->value};
    return true;
}

/* the file's declaration of a runtime table of n words, or of the function
   that fills them */
static uint32_t x86_cpu_symbol(Context *c, const char *name, AstQualifiedType t,
                               uint32_t loc)
{
    std::array<char, 48> padded = {};
    snprintf(padded.data(), sizeof padded - 16, "%s", name);
    uint32_t id = port::intern_copy(padded.data(), strlen(padded.data()));
    uint32_t s = library_implicit_declare(c, id, loc, t);
    uint32_t n = node_new(c, AstNodeKind::Variable, c->syms[s].ty, loc);
    node_at(c, n)->a = s;
    node_at(c, n)->flags = AstNodeFlagLvalue;
    return n;
}

uint32_t builtin_x86_cpu_build(Context *c, const Builtin *b, IdList *args,
                               uint32_t loc)
{
    AstQualifiedType word = type_basic(AstTypeKind::UnsignedInt);
    AstQualifiedType i = type_basic(AstTypeKind::Int);
    if (!target_is_x86_64(c)) {
        report_error(c, loc, "builtin '%s' requires an x86-64 target", b->name);
        return node_error_new(c, loc);
    }
    if (b->id == BuiltinId::CpuInit) {
        uint32_t fn = x86_cpu_symbol(
            c, "__cpu_indicator_init",
            type_function(c, type_basic(AstTypeKind::Void), {}, 0, 0), loc);
        uint32_t call =
            node_new(c, AstNodeKind::Call, type_basic(AstTypeKind::Void), loc);
        node_at(c, call)->a = conversion_decay(c, fn);
        return call;
    }
    uint32_t m = 0;
    if (args->size() == 1)
        m = (*args)[0];
    while (m && (node_at(c, m)->op == AstNodeKind::Cast ||
                 node_at(c, m)->op == AstNodeKind::Address))
        m = node_at(c, m)->a;
    if (!m || node_at(c, m)->op != AstNodeKind::String) {
        report_error(c, loc, "expression is not a string literal");
        return node_error_new(c, loc);
    }
    const Cstr *text = &c->strs[node_at(c, m)->a];
    bool is = b->id == BuiltinId::CpuIs;
    const X86CpuQuery *q = x86_cpu_query(text->s, is);
    if (!q) {
        report_error(c, loc, "invalid cpu feature string for builtin");
        return node_error_new(c, loc);
    }
    if (!q->table[0]) /* a feature clang no longer reads */
        return node_integer_new(c, 0, i, loc);
    /* __cpu_model: vendor, type, subtype and a word of features;
       __cpu_features2: three words of features */
    uint32_t words = 3;
    if (!strcmp(q->table, "__cpu_model"))
        words = 4;
    uint32_t table =
        x86_cpu_symbol(c, q->table, type_array(c, word, words, 0), loc);
    uint32_t at = node_new_operands(
        c, AstNodeKind::Index, word, loc, conversion_decay(c, table),
        node_integer_new(c, q->word, c->t_ptrdiff, loc));
    node_at(c, at)->flags = AstNodeFlagLvalue;
    uint32_t value = node_rvalue(c, at);
    if (is)
        return node_binary_new(c, lex::LexTokenEqualEqual, i, value,
                               node_integer_new(c, q->value, word, loc), loc);
    value = node_binary_new(c, lex::LexTokenGreaterGreater, word, value,
                            node_integer_new(c, q->value, i, loc), loc);
    value = node_binary_new(c, lex::LexTokenAmpersand, word, value,
                            node_integer_new(c, 1, word, loc), loc);
    return conversion_apply(c, value, i);
}

/* a builtin of frontend/x86-stencil-names.h: as above, its code the
   stencil of its row */
uint32_t builtin_x86_stencil_build(Context *c, const Builtin *b, IdList *args,
                                   AstQualifiedType rt, uint32_t loc)
{
    if (!target_is_x86_64(c)) {
        report_error(c, loc, "builtin '%s' requires an x86-64 target", b->name);
        return node_error_new(c, loc);
    }
    /* (a wrong number of arguments: the call has reported it) */
    if (args->size() != type_at(c, builtin_type(c, b))->n)
        return node_error_new(c, loc);
    /* (one whose instruction is a body of builtin-body.cpp: that body) */
    uint32_t body = x86_header_call_build(c, b->name, strlen(b->name),
                                          args->data(), args->size(), loc);
    if (body)
        return body;
    id_list_append(args, node_integer_new(c, builtin_stencil_row(b),
                                          type_basic(AstTypeKind::Int), loc));
    return builtin_node_new(c, BuiltinId::X86Stencil, rt, loc, args);
}

/* the arguments of a lane builtin are of the types it takes */
static bool lane_arguments_check(Context *c, const frontend::LaneBuiltin &row,
                                 const IdList &args)
{
    const bool reduces = row.form != frontend::LaneForm::Each;
    const std::string_view name = row.name;
    const AstQualifiedType first = node_at(c, args[0])->ty;
    for (uint32_t i = 0; i < args.size(); i++) {
        const AstQualifiedType t = node_at(c, args[i])->ty;
        AstQualifiedType element = t;
        if (type_is_vector(c, t))
            element = type_at(c, t)->base;
        const bool ldexp = i == 1 && name == "__builtin_elementwise_ldexp";
        const bool integer =
            ldexp || row.operand == frontend::LaneOperand::Integer;
        const bool shaped = !reduces || i || type_is_vector(c, t);
        if ((!i || ldexp) &&
            (!shaped || (integer ? !type_is_integer(c, element)
                                 : !type_is_float(c, element)))) {
            report_error(c, node_range(c, args[i]).b,
                         "%s argument must be a %s of %s types (was '%s')",
                         i ? "2nd" : "1st",
                         reduces ? "vector" : "scalar or vector",
                         integer ? "integer" : "floating-point", tyname(c, t));
            return false;
        }
        if (i && !ldexp && !reduces && !type_is_compatible(c, first, t)) {
            report_error(c, node_range(c, args[0]).b,
                         "arguments are of different types ('%s' vs '%s')",
                         tyname(c, first), tyname(c, t));
            return false;
        }
    }
    return true;
}

/* clang's type-generic vector builtins: on x86-64 a stencil
   (tools/gen-x86stencils.py, GENERIC), whose row is that of the first
   operand's shape, else a scalar operation per lane; the result is of the
   first operand's type, a reduction's of its element's */
uint32_t lane_generic_build(Context *c, const char *name,
                            const uint32_t *values, uint32_t n, uint32_t loc)
{
    IdList args;
    id_list_init(c, &args);
    const auto *row = frontend::lane_builtin(name);
    if (!n || (row && (n < row->least || n > row->most))) {
        for (auto value : common::vspan(values, n))
            id_list_append(&args, value);
        uint32_t wanted = 1;
        if (row)
            wanted = n < row->least ? row->least : row->most;
        builtin_arity_check(c, loc, wanted, &args);
        return node_error_new(c, loc);
    }
    /* the operands in their own types: no integer promotion */
    for (auto value : common::vspan(values, n)) {
        uint32_t a = conversion_decay(c, value);
        if (node_is_error(c, a))
            return a;
        id_list_append(
            &args,
            conversion_apply(c, a, ast_type_unqualified(node_at(c, a)->ty)));
    }
    AstQualifiedType t = ast_type_unqualified(node_at(c, args[0])->ty);
    AstQualifiedType element = t;
    unsigned width = 0;
    if (type_is_vector(c, t)) {
        width = static_cast<unsigned>(type_size(c, t));
        element = type_at(c, t)->base;
    }
    char kind = 'f';
    if (type_is_integer(c, element))
        kind = 'i';
    if (kind == 'i' && !strcmp(name, "__builtin_elementwise_popcount"))
        if (const uint32_t made =
                vector_wasm_operator(c, " popcnt_", args.data(), 1, t, loc))
            return made;
    std::array<char, 80> shaped;
    snprintf(shaped.data(), sizeof shaped, "%s/%u%c%u/%u", name, width, kind,
             static_cast<unsigned>(type_size(c, element)), n);

    if (row && !lane_arguments_check(c, *row, args))
        return node_error_new(c, loc);
    bool integer = kind == 'i';
    auto bytes = static_cast<unsigned>(type_size(c, element));
    const Builtin *found = {};
    if (target_is_x86_64(c))
        found = builtin_stencil_named(shaped.data());
    /* a scalar's square root with no stencil (x87's long double:
       llvm-libc's fputil::sqrt<long double> in V8): the target's own square
       root instruction, as clang's fsqrt; it sets no errno, as the builtin
       does not */
    if (!found && !width && n == 1 &&
        !strcmp(name, "__builtin_elementwise_sqrt") && type_is_float(c, t) &&
        (target_is_x86_64(c) || bytes < 16) &&
        type_kind(c, t) != AstTypeKind::Float128) {
        IdList one;
        id_list_init(c, &one);
        id_list_append(&one, args[0]);
        return builtin_node_new(c, BuiltinId::FastSqrt, t, loc, &one);
    }
    /* (no stencil, or an integer operation x86-64 has no lane instruction
       for) */
    if (!found || (width && integer)) {
        AstQualifiedType lanes_result = t;
        if (strstr(name, "reduce"))
            lanes_result = element;
        uint32_t body = 0;
        if (row)
            body = lanes_body_build(c, *row, args, lanes_result, loc);
        if (body)
            return body;
    }
    if (!found) {
        report_error(c, loc, "'%s' of this operand type is not supported",
                     name);
        return node_error_new(c, loc);
    }
    AstQualifiedType result = t;
    if (strstr(name, "reduce"))
        result = element;
    id_list_append(&args, node_integer_new(c, builtin_stencil_row(found),
                                           type_basic(AstTypeKind::Int), loc));
    return builtin_node_new(c, BuiltinId::X86Stencil, result, loc, &args);
}

/* The builtin converts its constant control to char, as Clang does. The final hidden
 * argument identifies the result projection and explicit-length variant. */
uint32_t builtin_x86_pcmpstr_build(Context *c, const Builtin *b, IdList *args,
                                   AstQualifiedType rt, uint32_t loc)
{
    bool explicit_length = !!strstr(b->name, "pcmpestr");
    unsigned count = 0;
    if (explicit_length) {
        count = 5;
    } else {
        count = 3;
    }
    I128 imm = 0;
    if (!target_is_x86_64(c)) {
        report_error(c, loc, "'%s' requires an x86-64 target", b->name);
        return node_error_new(c, loc);
    }
    if (args->size() != count)
        return node_error_new(c, loc);
    if (expression_has_side_effects(c, (*args)[count - 1]) ||
        !constant_integer(c, (*args)[count - 1], &imm)) {
        report_error(c, loc, "argument to '%s' must be a constant integer",
                     b->name);
        return node_error_new(c, loc);
    }
    const char *name = strstr(b->name, "str") + 3;
    unsigned kind = 0;
    if (name[0] == 'm') {
        kind = 1;
    } else if (name[1] == 'a') {
        kind = 2;
    } else if (name[1] == 'c') {
        kind = 3;
    } else if (name[1] == 'o') {
        kind = 4;
    } else if (name[1] == 's') {
        kind = 5;
    } else if (name[1] == 'z') {
        kind = 6;
    } else {
        kind = 0;
    }
    if (explicit_length)
        kind |= 8;
    return x86_pcmpstr_body_build(
        c, kind, static_cast<unsigned>(static_cast<uint8_t>(imm)), args->data(),
        rt, loc);
}

uint32_t builtin_x86_simd_build(Context *c, const Builtin *b, IdList *args,
                                AstQualifiedType rt, uint32_t loc)
{
    const char *name = b->name + sizeof("__builtin_ia32_") - 1;
    {
        uint32_t done = 0;
        if (builtin_x86_sse2_build(c, name, args, rt, loc, &done))
            return done;
    }
    if (!strcmp(name, "shufps")) {
        I128 imm = 0;
        if (args->size() != 3 || !constant_integer(c, (*args)[2], &imm) ||
            imm < 0 || imm > 255) {
            report_error(
                c, loc,
                "argument to '%s' must be a constant integer in range [0, 255]",
                b->name);
            return node_error_new(c, loc);
        }
        IdList lanes;
        id_list_init(c, &lanes);
        id_list_append(&lanes, (*args)[0]);
        id_list_append(&lanes, (*args)[1]);
        for (unsigned i = 0; i < 4; i++)
            id_list_append(
                &lanes,
                node_integer_new(c,
                                 (static_cast<unsigned>(imm) >> (2 * i) & 3) +
                                     (i >= 2 ? 4 : 0),
                                 type_basic(AstTypeKind::Int), loc));
        return builtin_node_new(c, BuiltinId::Shufflevector, rt, loc, &lanes);
    }
    if (args->size() != 2)
        return node_error_new(c, loc);
    bool shift = name[0] == 'p', cmp = name[0] == 'c';
    AstQualifiedType et = shift ? type_basic(AstTypeKind::UnsignedShort)
                          : cmp ? type_basic(AstTypeKind::Int)
                                : type_basic(AstTypeKind::Float);
    AstQualifiedType vt = type_vector(c, et, 16);
    std::array<uint32_t, 2> saved;
    std::array<uint32_t, 2> pre;
    for (unsigned i = 0; i < 2; i++) {
        AstQualifiedType t = node_at(c, (*args)[i])->ty;
        uint32_t sym = symbol_new(c, AstSymbolKind::Variable, 0, t, loc);
        c->syms[sym].sc = AstStorageClass::Auto;
        saved[i] = node_new(c, AstNodeKind::Variable, t, loc);
        node_at(c, saved[i])->a = sym;
        node_at(c, saved[i])->flags = AstNodeFlagLvalue;
        pre[i] = node_new_operands(c, AstNodeKind::Assign, t, loc, saved[i],
                                   (*args)[i]);
    }
    uint32_t sym = symbol_new(c, AstSymbolKind::Variable, 0, vt, loc);
    c->syms[sym].sc = AstStorageClass::Auto;
    uint32_t out = node_new(c, AstNodeKind::Variable, vt, loc);
    node_at(c, out)->a = sym;
    node_at(c, out)->flags = AstNodeFlagLvalue;
    uint32_t result = cast_insert(c, node_rvalue(c, out), rt, AstCastKind::Nop);
    for (unsigned i = 16 / type_size(c, et); i--;) {
        uint32_t a = node_rvalue(
            c, builtin_vector_lane(c, saved[0],
                                   shift ? et : type_basic(AstTypeKind::Float),
                                   i, loc));
        uint32_t value = 0;
        if (shift) {
            uint32_t count =
                conversion_apply(c, node_rvalue(c, saved[1]),
                                 type_basic(AstTypeKind::UnsignedInt));
            uint32_t valid = node_binary_new(
                c, lex::LexTokenLess, type_basic(AstTypeKind::Int), count,
                node_integer_new(c, 16, type_basic(AstTypeKind::UnsignedInt),
                                 loc),
                loc);
            value = node_binary_new(
                c,
                name[2] == 'l' ? lex::LexTokenLessLess
                               : lex::LexTokenGreaterGreater,
                type_basic(AstTypeKind::UnsignedInt),
                conversion_apply(c, a, type_basic(AstTypeKind::UnsignedInt)),
                count, loc);
            value = conditional_build(
                c, valid, value,
                node_integer_new(c, 0, type_basic(AstTypeKind::UnsignedInt),
                                 loc),
                loc);
            value = conversion_apply(c, value, et);
        } else {
            uint32_t rhs = node_rvalue(
                c, builtin_vector_lane(c, saved[1],
                                       type_basic(AstTypeKind::Float), i, loc));
            uint32_t cond =
                node_binary_new(c,
                                cmp ? lex::LexTokenLessEqual
                                : !strcmp(name, "maxps") ? lex::LexTokenGreater
                                                         : lex::LexTokenLess,
                                type_basic(AstTypeKind::Int), a, rhs, loc);
            if (cmp) {
                value =
                    conditional_build(c, cond, node_integer_new(c, 0, et, loc),
                                      node_integer_new(c, -1, et, loc), loc);
            } else {
                value = conditional_build(c, cond, a, rhs, loc);
            }
        }
        uint32_t dst = builtin_vector_lane(c, out, et, i, loc);
        result = lowering_sequence(
            c, node_new_operands(c, AstNodeKind::Assign, et, loc, dst, value),
            result);
    }
    return lowering_sequence(c, pre[0], lowering_sequence(c, pre[1], result));
}

} // namespace cc

} // extern "C++"
