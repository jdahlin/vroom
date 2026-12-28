/* vcc front end: x86 SSE and pcmpstr builtins in ordinary vector lanes; see builtin-table.c for where a builtin's other facts live */
#include <array>
#include "cc-internal.h"
#include "frontend/c/ast-builder.h"
#include "frontend/c/cpu-supports.h"
#include "frontend/wasm-builtins.h"
#include "frontend/x86-instructions.h"
#include "common/span.h"

namespace cc
{

CC_PRIVATE uint32_t builtin_x86_addcarry_build(cc::Context *c,
                                               const cc::Builtin *b,
                                               const cc::IdList *args,
                                               uint32_t loc)
{
    std::array<uint32_t, 4> saved;
    uint32_t pre = 0;
    uint32_t assign = 0;

    if (!cc::target_is_x86_64(c)) {
        cc::report_error(c, loc, "builtin '%s' requires an x86-64 target",
                         b->name);
        return cc::node_error_new(c, loc);
    }
    if (args->size() != 4) {
        cc::builtin_arity_check(c, loc, 4, args);
        return cc::node_error_new(c, loc);
    }
    for (unsigned i = 0; i < 4; ++i) {
        c->cv_arg = i;
        c->cv_callee = loc;
        uint32_t arg = cc::conversion_apply_as(
            c, cc::conversion_decay(c, (*args)[i]),
            cc::builtin_signature_type(c, b->sig[i + 1]),
            cc::CcConversionContextArgument, loc);
        if (cc::node_is_error(c, arg))
            return cc::node_error_new(c, loc);
        saved[i] = cc::lowering_save(c, arg, &assign);
        pre = cc::lowering_sequence(c, pre, assign);
    }

    /* Add the two words and then the normalized carry byte. Either
       addition can overflow. Compute the carry before storing the result
       through a pointer that can alias an input. */
    uint32_t carry_in =
        cc::conversion_apply(c, saved[0], cc::type_basic(cc::AstTypeBool));
    uint32_t first =
        cc::binary_build(c, lex::LexTokenPlus, saved[1], saved[2], loc);
    first = cc::lowering_save(c, first, &assign);
    pre = cc::lowering_sequence(c, pre, assign);
    uint32_t sum = cc::binary_build(c, lex::LexTokenPlus, first, carry_in, loc);
    sum = cc::lowering_save(c, sum, &assign);
    pre = cc::lowering_sequence(c, pre, assign);
    uint32_t carry_first =
        cc::binary_build(c, lex::LexTokenLess, first, saved[1], loc);
    uint32_t carry_second =
        cc::binary_build(c, lex::LexTokenLess, sum, first, loc);
    uint32_t carry =
        cc::binary_build(c, lex::LexTokenPipe, carry_first, carry_second, loc);
    carry = cc::lowering_save(
        c,
        cc::conversion_apply(c, carry, cc::type_basic(cc::AstTypeUnsignedChar)),
        &assign);
    pre = cc::lowering_sequence(c, pre, assign);
    uint32_t store =
        cc::assignment_build(c, 0, cc::dereference_build(c, saved[3], loc),
                             cc::node_rvalue(c, sum), loc);
    return cc::lowering_sequence(
        c, pre, cc::lowering_sequence(c, store, cc::node_rvalue(c, carry)));
}

/* a builtin of frontend/x86-instructions.h: the node keeps its arguments and
   its row; code generation checks the feature and emits the instruction */
CC_PRIVATE uint32_t builtin_x86_instruction_build(cc::Context *c,
                                                  const cc::Builtin *b,
                                                  cc::IdList *args,
                                                  cc::AstQualifiedType rt,
                                                  uint32_t loc)
{
    unsigned row = 0;
    auto count = static_cast<unsigned>(frontend::x86_instructions.size());

    while (row < count && strcmp(frontend::x86_instructions[row].name, b->name))
        row++;
    if (!cc::target_is_x86_64(c)) {
        cc::report_error(c, loc, "builtin '%s' requires an x86-64 target",
                         b->name);
        return cc::node_error_new(c, loc);
    }
    /* one instruction without a row (the registry declares them beside the
       table): an asm body, as the header's intrinsic */
    if (row == count) {
        uint32_t body = cc::x86_header_call_build(
            c, b->name, strlen(b->name), args->data(), args->size(), loc);

        if (body)
            return body;
    }
    if (row == count ||
        args->size() + 1 != strlen(frontend::x86_instructions[row].signature))
        return cc::node_error_new(c, loc);
    cc::id_list_append(args, cc::node_integer_new(
                                 c, row, cc::type_basic(cc::AstTypeInt), loc));
    return cc::builtin_node_new(c, cc::CcBuiltinX86Instruction, rt, loc, args);
}

/* a builtin of frontend/wasm-builtins.h: likewise */
CC_PRIVATE uint32_t builtin_wasm_build(cc::Context *c, const cc::Builtin *b,
                                       cc::IdList *args,
                                       cc::AstQualifiedType rt, uint32_t loc)
{
    const frontend::WasmBuiltin *row = frontend::wasm_builtin_named(b->name);

    if (!pp::target_is_wasm(c->o->target)) {
        cc::report_error(c, loc, "builtin '%s' requires a WebAssembly target",
                         b->name);
        return cc::node_error_new(c, loc);
    }
    cc::id_list_append(
        args, cc::node_integer_new(c, row - frontend::wasm_builtins.data(),
                                   cc::type_basic(cc::AstTypeInt), loc));
    return cc::builtin_node_new(c, cc::CcBuiltinWasm, rt, loc, args);
}

/* __builtin_wasm_test_function_pointer_signature(F), with clang's checks */
CC_PRIVATE uint32_t builtin_wasm_function_test_build(cc::Context *c,
                                                     cc::IdList *args,
                                                     cc::AstQualifiedType rt,
                                                     uint32_t loc)
{
    if (!pp::target_is_wasm(c->o->target)) {
        cc::report_error(c, loc, "builtin '%s' requires a WebAssembly target",
                         "__builtin_wasm_test_function_pointer_signature");
        return cc::node_error_new(c, loc);
    }
    if (!(c->o->wasm_features & ::wasm::FeatureGc)) {
        cc::report_error(
            c, loc,
            "'__builtin_wasm_test_function_pointer_signature' needs target "
            "feature gc");
        return cc::node_error_new(c, loc);
    }
    if (args->size() != 1) {
        const char *amount = "many";
        if (args->empty())
            amount = "few";
        cc::report_error(c, loc,
                         "too %s arguments to function call, expected 1, "
                         "have %u",
                         amount, static_cast<unsigned>(args->size()));
        return cc::node_error_new(c, loc);
    }
    const cc::AstQualifiedType type = cc::node_at(c, (*args)[0])->ty;
    if (cc::type_kind(c, type) != cc::AstTypePointer ||
        cc::type_kind(c, cc::type_at(c, type)->base) != cc::AstTypeFunction) {
        cc::report_error(c, loc,
                         "used type '%s' where function pointer is required",
                         cc::tyname(c, type));
        return cc::node_error_new(c, loc);
    }
    return cc::builtin_node_new(c, cc::CcBuiltinWasmFunctionTest, rt, loc,
                                args);
}

/* a builtin's node nothing after which is reached */
CC_PRIVATE bool builtin_is_noreturn(const cc::Context *c, const cc::Node *x)
{
    if (x->aux == cc::CcBuiltinWasm) {
        const uint32_t row = c->lists[x->b + x->c - 1];
        return frontend::wasm_builtins[static_cast<size_t>(
                                           c->ipool[cc::node_at(c, row)->a])]
                   .form == frontend::WasmBuiltinForm::Throw;
    }
    return x->aux == cc::CcBuiltinUnreachable || x->aux == cc::CcBuiltinTrap;
}

/* __builtin_cpu_supports, __builtin_cpu_is and __builtin_cpu_init: as
   clang, reads of the tables the C runtime fills (frontend/c/cpu-supports.h) */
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
static uint32_t x86_cpu_symbol(cc::Context *c, const char *name,
                               cc::AstQualifiedType t, uint32_t loc)
{
    std::array<char, 48> padded = {};
    snprintf(padded.data(), sizeof padded - 16, "%s", name);
    uint32_t id = port::intern_copy(padded.data(), strlen(padded.data()));
    uint32_t s = cc::library_implicit_declare(c, id, loc, t);
    uint32_t n = cc::node_new(c, cc::AstNodeVariable, c->syms[s].ty, loc);
    cc::node_at(c, n)->a = s;
    cc::node_at(c, n)->flags = cc::AstNodeFlagLvalue;
    return n;
}

CC_PRIVATE uint32_t builtin_x86_cpu_build(cc::Context *c, const cc::Builtin *b,
                                          cc::IdList *args, uint32_t loc)
{
    cc::AstQualifiedType word = cc::type_basic(cc::AstTypeUnsignedInt);
    cc::AstQualifiedType i = cc::type_basic(cc::AstTypeInt);
    if (!cc::target_is_x86_64(c)) {
        cc::report_error(c, loc, "builtin '%s' requires an x86-64 target",
                         b->name);
        return cc::node_error_new(c, loc);
    }
    if (b->id == cc::CcBuiltinCpuInit) {
        uint32_t fn =
            x86_cpu_symbol(c, "__cpu_indicator_init",
                           cc::type_function(c, cc::type_basic(cc::AstTypeVoid),
                                             nullptr, 0, 0),
                           loc);
        uint32_t call = cc::node_new(c, cc::AstNodeCall,
                                     cc::type_basic(cc::AstTypeVoid), loc);
        cc::node_at(c, call)->a = cc::conversion_decay(c, fn);
        return call;
    }
    uint32_t m = 0;
    if (args->size() == 1)
        m = (*args)[0];
    while (m && (cc::node_at(c, m)->op == cc::AstNodeCast ||
                 cc::node_at(c, m)->op == cc::AstNodeAddress))
        m = cc::node_at(c, m)->a;
    if (!m || cc::node_at(c, m)->op != cc::AstNodeString) {
        cc::report_error(c, loc, "expression is not a string literal");
        return cc::node_error_new(c, loc);
    }
    const Cstr *text = &c->strs[cc::node_at(c, m)->a];
    bool is = b->id == cc::CcBuiltinCpuIs;
    const X86CpuQuery *q = x86_cpu_query(text->s, is);
    if (!q) {
        cc::report_error(c, loc, "invalid cpu feature string for builtin");
        return cc::node_error_new(c, loc);
    }
    if (!q->table[0]) /* a feature clang no longer reads */
        return cc::node_integer_new(c, 0, i, loc);
    /* __cpu_model: vendor, type, subtype and a word of features;
       __cpu_features2: three words of features */
    uint32_t words = 3;
    if (!strcmp(q->table, "__cpu_model"))
        words = 4;
    uint32_t table =
        x86_cpu_symbol(c, q->table, cc::type_array(c, word, words, 0), loc);
    uint32_t at = cc::node_new_operands(
        c, cc::AstNodeIndex, word, loc, cc::conversion_decay(c, table),
        cc::node_integer_new(c, q->word, c->t_ptrdiff, loc));
    cc::node_at(c, at)->flags = cc::AstNodeFlagLvalue;
    uint32_t value = cc::node_rvalue(c, at);
    if (is)
        return cc::node_binary_new(c, lex::LexTokenEqualEqual, i, value,
                                   cc::node_integer_new(c, q->value, word, loc),
                                   loc);
    value = cc::node_binary_new(c, lex::LexTokenGreaterGreater, word, value,
                                cc::node_integer_new(c, q->value, i, loc), loc);
    value = cc::node_binary_new(c, lex::LexTokenAmpersand, word, value,
                                cc::node_integer_new(c, 1, word, loc), loc);
    return cc::conversion_apply(c, value, i);
}

/* a builtin of frontend/x86-stencil-names.h: as above, its code the
   stencil of its row */
CC_PRIVATE uint32_t builtin_x86_stencil_build(cc::Context *c,
                                              const cc::Builtin *b,
                                              cc::IdList *args,
                                              cc::AstQualifiedType rt,
                                              uint32_t loc)
{
    if (!cc::target_is_x86_64(c)) {
        cc::report_error(c, loc, "builtin '%s' requires an x86-64 target",
                         b->name);
        return cc::node_error_new(c, loc);
    }
    /* (a wrong number of arguments: the call has reported it) */
    if (args->size() != cc::type_at(c, cc::builtin_type(c, b))->n)
        return cc::node_error_new(c, loc);
    /* (one whose instruction is a body of builtin-body.cpp: that body) */
    uint32_t body = cc::x86_header_call_build(c, b->name, strlen(b->name),
                                              args->data(), args->size(), loc);
    if (body)
        return body;
    cc::id_list_append(
        args, cc::node_integer_new(c, cc::builtin_stencil_row(b),
                                   cc::type_basic(cc::AstTypeInt), loc));
    return cc::builtin_node_new(c, cc::CcBuiltinX86Stencil, rt, loc, args);
}

/* clang's type-generic vector builtins: on x86-64 a stencil
   (tools/gen-x86stencils.py, GENERIC), whose row is that of the first
   operand's shape, else a scalar operation per lane; the result is of the
   first operand's type, a reduction's of its element's */
CC_PRIVATE uint32_t lane_generic_build(cc::Context *c, const char *name,
                                       const uint32_t *values, uint32_t n,
                                       uint32_t loc)
{
    cc::IdList args;
    cc::id_list_init(c, &args);
    if (!n) {
        cc::builtin_arity_check(c, loc, 1, &args);
        return cc::node_error_new(c, loc);
    }
    /* the operands in their own types: no integer promotion */
    for (auto value : common::vspan(values, n)) {
        uint32_t a = cc::conversion_decay(c, value);
        cc::id_list_append(
            &args, cc::conversion_apply(
                       c, a, cc::ast_type_unqualified(cc::node_at(c, a)->ty)));
    }
    cc::AstQualifiedType t =
        cc::ast_type_unqualified(cc::node_at(c, args[0])->ty);
    cc::AstQualifiedType element = t;
    unsigned width = 0;
    if (cc::type_is_vector(c, t)) {
        width = static_cast<unsigned>(cc::type_size(c, t));
        element = cc::type_at(c, t)->base;
    }
    char kind = 'f';
    if (cc::type_is_integer(c, element))
        kind = 'i';
    if (kind == 'i' && !strcmp(name, "__builtin_elementwise_popcount"))
        if (const uint32_t made =
                cc::vector_wasm_operator(c, " popcnt_", args.data(), 1, t, loc))
            return made;
    std::array<char, 80> shaped;
    snprintf(shaped.data(), sizeof shaped, "%s/%u%c%u/%u", name, width, kind,
             static_cast<unsigned>(cc::type_size(c, element)), n);

    bool integer = kind == 'i';
    if (!integer && !cc::type_is_float(c, element)) {
        const char *wanted = "a scalar or vector of integer types";
        if (strstr(name, "reduce"))
            wanted = "a vector of integer types";
        else if (strstr(name, "sqrt") || strstr(name, "fma"))
            wanted = "a scalar or vector of floating-point types";
        cc::report_error(c, loc, "1st argument must be %s (was '%s')", wanted,
                         cc::tyname(c, t));
        return cc::node_error_new(c, loc);
    }
    auto bytes = static_cast<unsigned>(cc::type_size(c, element));
    const cc::Builtin *found = nullptr;
    if (cc::target_is_x86_64(c))
        found = cc::builtin_stencil_named(shaped.data());
    /* a scalar's square root with no stencil (x87's long double:
       llvm-libc's fputil::sqrt<long double> in V8): the target's own square
       root instruction, as clang's fsqrt; it sets no errno, as the builtin
       does not */
    if (!found && !width && n == 1 &&
        !strcmp(name, "__builtin_elementwise_sqrt") &&
        cc::type_is_float(c, t) && (cc::target_is_x86_64(c) || bytes < 16) &&
        cc::type_kind(c, t) != cc::AstTypeFloat128) {
        cc::IdList one;
        cc::id_list_init(c, &one);
        cc::id_list_append(&one, args[0]);
        return cc::builtin_node_new(c, cc::CcBuiltinFastSqrt, t, loc, &one);
    }
    /* (no stencil, or an integer operation x86-64 has no lane instruction
       for) */
    if (!found || (width && integer)) {
        cc::AstQualifiedType lanes_result = t;
        if (strstr(name, "reduce"))
            lanes_result = element;
        uint32_t body = cc::lanes_body_build(c, name + 10, args.data(),
                                             args.size(), width / bytes, bytes,
                                             integer, lanes_result, loc);
        if (body)
            return body;
    }
    if (!found) {
        cc::report_error(c, loc, "'%s' of this operand type is not supported",
                         name);
        return cc::node_error_new(c, loc);
    }
    cc::AstQualifiedType result = t;
    if (strstr(name, "reduce"))
        result = element;
    cc::id_list_append(
        &args, cc::node_integer_new(c, cc::builtin_stencil_row(found),
                                    cc::type_basic(cc::AstTypeInt), loc));
    return cc::builtin_node_new(c, cc::CcBuiltinX86Stencil, result, loc, &args);
}

/* The builtin converts its constant control to char, as Clang does. The final hidden
 * argument identifies the result projection and explicit-length variant. */
CC_PRIVATE uint32_t builtin_x86_pcmpstr_build(cc::Context *c,
                                              const cc::Builtin *b,
                                              cc::IdList *args,
                                              cc::AstQualifiedType rt,
                                              uint32_t loc)
{
    bool explicit_length = strstr(b->name, "pcmpestr") != nullptr;
    unsigned count = 0;
    if (explicit_length) {
        count = 5;
    } else {
        count = 3;
    }
    I128 imm = 0;
    if (!cc::target_is_x86_64(c)) {
        cc::report_error(c, loc, "'%s' requires an x86-64 target", b->name);
        return cc::node_error_new(c, loc);
    }
    if (args->size() != count)
        return cc::node_error_new(c, loc);
    if (cc::expression_has_side_effects(c, (*args)[count - 1]) ||
        !cc::constant_integer(c, (*args)[count - 1], &imm)) {
        cc::report_error(c, loc, "argument to '%s' must be a constant integer",
                         b->name);
        return cc::node_error_new(c, loc);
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
    return cc::x86_pcmpstr_body_build(
        c, kind, static_cast<unsigned>(static_cast<uint8_t>(imm)), args->data(),
        rt, loc);
}

CC_PRIVATE uint32_t builtin_x86_simd_build(cc::Context *c, const cc::Builtin *b,
                                           cc::IdList *args,
                                           cc::AstQualifiedType rt,
                                           uint32_t loc)
{
    const char *name = b->name + sizeof("__builtin_ia32_") - 1;
    {
        uint32_t done = 0;
        if (cc::builtin_x86_sse2_build(c, name, args, rt, loc, &done))
            return done;
    }
    if (!strcmp(name, "shufps")) {
        I128 imm = 0;
        if (args->size() != 3 || !cc::constant_integer(c, (*args)[2], &imm) ||
            imm < 0 || imm > 255) {
            cc::report_error(
                c, loc,
                "argument to '%s' must be a constant integer in range [0, 255]",
                b->name);
            return cc::node_error_new(c, loc);
        }
        cc::IdList lanes;
        cc::id_list_init(c, &lanes);
        cc::id_list_append(&lanes, (*args)[0]);
        cc::id_list_append(&lanes, (*args)[1]);
        for (unsigned i = 0; i < 4; i++)
            cc::id_list_append(&lanes,
                               cc::node_integer_new(
                                   c,
                                   (static_cast<unsigned>(imm) >> (2 * i) & 3) +
                                       (i >= 2 ? 4 : 0),
                                   cc::type_basic(cc::AstTypeInt), loc));
        return cc::builtin_node_new(c, cc::CcBuiltinShufflevector, rt, loc,
                                    &lanes);
    }
    if (args->size() != 2)
        return cc::node_error_new(c, loc);
    bool shift = name[0] == 'p', cmp = name[0] == 'c';
    cc::AstQualifiedType et = 0;
    if (shift) {
        et = cc::type_basic(cc::AstTypeUnsignedShort);
    } else if (cmp) {
        et = cc::type_basic(cc::AstTypeInt);
    } else {
        et = cc::type_basic(cc::AstTypeFloat);
    }
    cc::AstQualifiedType vt = cc::type_vector(c, et, 16);
    std::array<uint32_t, 2> saved;
    std::array<uint32_t, 2> pre;
    for (unsigned i = 0; i < 2; i++) {
        cc::AstQualifiedType t = cc::node_at(c, (*args)[i])->ty;
        uint32_t sym = cc::symbol_new(c, cc::AstSymbolVariable, 0, t, loc);
        c->syms[sym].sc = cc::AstStorageAuto;
        saved[i] = cc::node_new(c, cc::AstNodeVariable, t, loc);
        cc::node_at(c, saved[i])->a = sym;
        cc::node_at(c, saved[i])->flags = cc::AstNodeFlagLvalue;
        pre[i] = cc::node_new_operands(c, cc::AstNodeAssign, t, loc, saved[i],
                                       (*args)[i]);
    }
    uint32_t sym = cc::symbol_new(c, cc::AstSymbolVariable, 0, vt, loc);
    c->syms[sym].sc = cc::AstStorageAuto;
    uint32_t out = cc::node_new(c, cc::AstNodeVariable, vt, loc);
    cc::node_at(c, out)->a = sym;
    cc::node_at(c, out)->flags = cc::AstNodeFlagLvalue;
    uint32_t result =
        cc::cast_insert(c, cc::node_rvalue(c, out), rt, cc::AstCastNop);
    for (unsigned i = 16 / cc::type_size(c, et); i--;) {
        uint32_t a = cc::node_rvalue(
            c, cc::builtin_vector_lane(
                   c, saved[0], shift ? et : cc::type_basic(cc::AstTypeFloat),
                   i, loc));
        uint32_t value = 0;
        if (shift) {
            uint32_t count =
                cc::conversion_apply(c, cc::node_rvalue(c, saved[1]),
                                     cc::type_basic(cc::AstTypeUnsignedInt));
            uint32_t valid = cc::node_binary_new(
                c, lex::LexTokenLess, cc::type_basic(cc::AstTypeInt), count,
                cc::node_integer_new(
                    c, 16, cc::type_basic(cc::AstTypeUnsignedInt), loc),
                loc);
            value = cc::node_binary_new(
                c,
                name[2] == 'l' ? lex::LexTokenLessLess
                               : lex::LexTokenGreaterGreater,
                cc::type_basic(cc::AstTypeUnsignedInt),
                cc::conversion_apply(c, a,
                                     cc::type_basic(cc::AstTypeUnsignedInt)),
                count, loc);
            value = cc::conditional_build(
                c, valid, value,
                cc::node_integer_new(
                    c, 0, cc::type_basic(cc::AstTypeUnsignedInt), loc),
                loc);
            value = cc::conversion_apply(c, value, et);
        } else {
            uint32_t rhs = cc::node_rvalue(
                c, cc::builtin_vector_lane(
                       c, saved[1], cc::type_basic(cc::AstTypeFloat), i, loc));
            uint32_t cond = cc::node_binary_new(
                c,
                cmp                      ? lex::LexTokenLessEqual
                : !strcmp(name, "maxps") ? lex::LexTokenGreater
                                         : lex::LexTokenLess,
                cc::type_basic(cc::AstTypeInt), a, rhs, loc);
            if (cmp) {
                value = cc::conditional_build(
                    c, cond, cc::node_integer_new(c, 0, et, loc),
                    cc::node_integer_new(c, -1, et, loc), loc);
            } else {
                value = cc::conditional_build(c, cond, a, rhs, loc);
            }
        }
        uint32_t dst = cc::builtin_vector_lane(c, out, et, i, loc);
        result = cc::lowering_sequence(
            c, cc::node_new_operands(c, cc::AstNodeAssign, et, loc, dst, value),
            result);
    }
    return cc::lowering_sequence(c, pre[0],
                                 cc::lowering_sequence(c, pre[1], result));
}

} // namespace cc
