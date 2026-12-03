/* vcc code generator, arm64 on the shared walker: a trial (doc/PLAN-walker-a64.md), behind
 * -fa64-walker.  The walker's operations as arm64 records for integer scalars, frame and
 * symbol memory, branches and direct or indirect calls; every other operation gives the
 * function up, and the direct generator (func.cpp) compiles it instead. */
#include "common/literal.h"
#include "../../../codegen/codegen-internal.h"
#include "../../../codegen/walk/walk.h"

static __attribute__((noreturn)) void a64w_bail(codegen_context *e,
                                                const char *what)
{
    e->vir_failure_reason = what;
    _longjmp(e->bail_jump, 1);
}

static thread_local codegen_function_instance a64w_instance;
static thread_local bool a64w_finished;

/* the walker numbers its labels itself: the record layer's up to l */
static uint32_t a64w_label_get(codegen_context *e, uint32_t l)
{
    while (e->label_count <= l)
        a64_label_new(e);
    return l;
}

/* ---------------- the function ---------------- */

VPRIV void a64w_begin(codegen_context *e, uint32_t s)
{
    em_switch_values_reset(e);
    e->record_count = 0;
    e->debug_row_count = 0;
    codegen_debug_function_begin(e);
    e->raw.n = 0;
    e->label_count = 0;
    e->known_value_count = 0, e->known_values_valid = 0,
    e->known_value_state_count = 0, e->array_element_count = 0;
    e->frame_offset = e->frame_maximum = e->outgoing_argument_bytes_max =
        e->compound_literal_top = 0;
    e->slot_allocation_count = e->live_slot_count = 0;
    e->frame_alignment = 16, e->vla_size_count = 0;
    e->dynamic_frame = e->has_calls = false;
    e->temporaries_in_use = 0;
    /* only callee-saved temporaries, so a call spills nothing */
    e->temporaries_reserved = 0;
    for (int i = 0; i < CODEGEN_TEMPORARY_COUNT; i++)
        if (codegen_temporary_registers[i] < 19)
            e->temporaries_reserved |= 1u << i;
    e->callee_saved_used = 0;
    e->saves_d8_d15 = e->saves_x29 = false;
    e->loop_count = e->cleanup_count = 0;
    a64_eh_function_begin(e);
    e->case_count = 0;
    e->jump_table_count = e->jump_table_label_count = 0;
    e->dry_run_depth = 0;
    e->asm_statement_count = 0;
    e->inline_depth = 0;
    e->local_register_candidate_count = 0;
    e->inline_free_temporaries = 0, e->spill = 0;
    e->is_variadic = false;
    e->musttail = e->sibling = false;
    memset(&a64w_instance, 0, sizeof a64w_instance);
    a64w_instance.function = s;
    e->function_instance = &a64w_instance;
    a64w_label_get(e, 0);
}

VPRIV void a64w_locals_begin(codegen_context *e, uint32_t s)
{
    (void)e, (void)s;
}

VPRIV bool a64w_local(codegen_context *e, uint32_t s, codegen_lvalue *l)
{
    (void)e, (void)s, (void)l;
    return false;
}

VPRIV bool a64w_byref(codegen_context *e, uint32_t s)
{
    (void)e, (void)s;
    return false;
}

/* the walker's frame offsets are the record layer's: negative, from the frame base */
VPRIV void a64w_slot(codegen_context *e, int64_t off, uint64_t size,
                     uint32_t align, int kind)
{
    (void)size, (void)kind;
    if (align > 16)
        a64w_bail(e, "over-aligned slot");
    if (-off > e->frame_maximum)
        e->frame_offset = e->frame_maximum = -off;
}

VPRIV void a64w_classify(codegen_context *e, cc::ast_qualified_type t,
                         walk_argument *a, bool unnamed)
{
    cc::Context *c = e->compile_context;

    if (!(codegen_type_is_integer(c, t) || codegen_type_is_pointer(c, t)) ||
        codegen_type_size(c, t) > 8)
        a64w_bail(e, "classify: not an integer scalar");
    *a = VCC_LITERAL(walk_argument, 0);
    a->eightbyte_count = 1;
    a->classes[0] = WALK_ARGUMENT_INTEGER;
    a->size = codegen_type_size(c, t);
    a->align = codegen_type_alignment(c, t);
    a->is_unnamed = unnamed;
}

VPRIV void a64w_params(codegen_context *e, walk_argument *a, int n,
                       const walk_argument *r, bool variadic)
{
    if (r || variadic || n > 8)
        a64w_bail(e, "params: record result, variadic or on the stack");
    for (int i = 0; i < n; i++)
        a64_record_emit_memory(e, A64_OP_ST, 3, 0, i, A64_REGISTER_FRAME,
                               a[i].slot);
}

VPRIV codegen_value a64w_call(codegen_context *e, uint32_t ref,
                              codegen_value *fn, const walk_argument *a, int n,
                              bool variadic, const walk_argument *r,
                              cc::ast_qualified_type rt)
{
    cc::Context *c = e->compile_context;

    if (r || n > 8 || (variadic && CODEGEN_IS_DARWIN(c)))
        a64w_bail(e, "call: record result or stack arguments");
    if (!codegen_type_is_void(c, rt) &&
        (!(codegen_type_is_integer(c, rt) || codegen_type_is_pointer(c, rt)) ||
         codegen_type_size(c, rt) > 8))
        a64w_bail(e, "call: result not an integer scalar");
    if (e->musttail || e->sibling)
        a64w_bail(e, "tail call");
    int target = -1;
    if (!ref)
        target = toreg(e, fn);
    for (int i = 0; i < n; i++)
        a64_record_emit_memory(e, A64_OP_LD, 3, 0, i, A64_REGISTER_FRAME,
                               a[i].slot);
    e->has_calls = true;
    if (ref) {
        codegen_reference_note(e, ref);
        a64_record_emit(e, A64_OP_BL)->reference = ref;
    } else {
        a64_record_emit_move(e, 1, R_X16, target);
        a64_record_emit(e, A64_OP_BLR)->rn = R_X16;
        tfree(e, target);
    }
    if (codegen_type_is_void(c, rt))
        return codegen_value_none();
    int result = treg(e);
    a64_record_emit_move(e, 1, result, 0);
    if (codegen_type_size(c, rt) < 8)
        extend(e, result, result, static_cast<int>(codegen_type_size(c, rt)),
               codegen_type_is_signed(c, rt));
    return codegen_value_register(result);
}

VPRIV void a64w_ret(codegen_context *e, codegen_value *v,
                    cc::ast_qualified_type t, uint32_t lbl)
{
    cc::Context *c = e->compile_context;

    if (v) {
        if (codegen_type_is_float(c, t) || codegen_type_size(c, t) > 8)
            a64w_bail(e, "return: not an integer scalar");
        int r = toreg(e, v);
        if (codegen_type_size(c, t) < 8)
            extend(e, r, r, static_cast<int>(codegen_type_size(c, t)),
                   codegen_type_is_signed(c, t));
        a64_record_emit_move(e, 1, 0, r);
        tfree(e, r);
    }
    a64w_jump(e, lbl);
}

VPRIV void a64w_finish(codegen_context *e, uint32_t s)
{
    e->function_instance = nullptr;
    a64_function_finish(e, s);
    a64w_finished = true;
}

VPRIV void a64w_ecx_free(codegen_context *e)
{
    (void)e;
}
VPRIV void a64w_dbgrow(codegen_context *e, uint32_t loc)
{
    (void)e, (void)loc;
}
VPRIV bool a64w_tail_return(codegen_context *e, uint32_t expr)
{
    uint32_t callee;

    /* tail calls are the direct generator's */
    if (em_tail_candidate(e, e->walk_state->function_symbol, expr, 8, &callee))
        a64w_bail(e, "tail call");
    return false;
}
VPRIV bool a64w_ldmem(void)
{
    return false;
}
VPRIV bool a64w_i128mem(void)
{
    return false;
}

/* ---------------- control ---------------- */

VPRIV void a64w_label(codegen_context *e, uint32_t l)
{
    /* a label may be the target of a jump back: placed whatever the counts say */
    a64_label_define_forced(e, a64w_label_get(e, l));
    walk_array_elements_clear(e, UINT32_MAX);
}

VPRIV void a64w_jump(codegen_context *e, uint32_t l)
{
    a64_jump_emit(e, a64w_label_get(e, l));
}

VPRIV void a64w_cmpbr(codegen_context *e, int op, int size, bool sgn,
                      codegen_value a, codegen_value b, uint32_t lbl)
{
    int condition = emit_cmp(e, op, size == 8, sgn, &a, &b);

    a64_branch_condition_emit(e, condition, a64w_label_get(e, lbl));
    val_free(e, &a), val_free(e, &b);
}

VPRIV void a64w_brz(codegen_context *e, codegen_value a, int size, bool nz,
                    uint32_t lbl)
{
    int r = toreg(e, &a);

    a64_branch_compare_zero_emit(e, nz, size == 8, r, a64w_label_get(e, lbl));
    tfree(e, r);
}

/* ---------------- registers and memory ---------------- */

VPRIV int a64w_treg(codegen_context *e)
{
    return treg(e);
}
VPRIV void a64w_tfree(codegen_context *e, int r)
{
    tfree(e, r);
}
VPRIV void a64w_tkeep(codegen_context *e, int r)
{
    int i = codegen_temporary_index(r);

    if (i >= 0)
        e->temporaries_in_use |= 1u << i;
}
VPRIV void a64w_mov(codegen_context *e, int rd, int rs)
{
    a64_record_emit_move(e, 1, rd, rs);
}
VPRIV int a64w_nfree(codegen_context *e)
{
    return CODEGEN_TEMPORARY_COUNT -
           __builtin_popcount(e->temporaries_in_use | e->temporaries_reserved);
}
VPRIV int a64w_nffree(codegen_context *e)
{
    (void)e;
    return 0;
}
VPRIV int a64w_toreg(codegen_context *e, codegen_value *v)
{
    return toreg(e, v);
}
VPRIV void a64w_load(codegen_context *e, int rd, const codegen_lvalue *l,
                     int size, bool sgn)
{
    a64_lvalue_load(e, rd, l, size, sgn && size < 8);
}
VPRIV void a64w_store(codegen_context *e, int rs, const codegen_lvalue *l,
                      int size)
{
    a64_lvalue_store(e, rs, l, 0, size);
}
VPRIV int a64w_laddr(codegen_context *e, const codegen_lvalue *l)
{
    codegen_lvalue copy = *l;
    codegen_value v = laddr(e, &copy);

    return toreg(e, &v);
}
VPRIV void a64w_copy(codegen_context *e, int rdst, int rsrc, uint64_t n)
{
    if (n > 128)
        a64w_bail(e, "copy: large");
    copy_mem(e, rdst, rsrc, n);
}
VPRIV void a64w_zero(codegen_context *e, int rdst, uint64_t n)
{
    if (n > 256)
        a64w_bail(e, "zero: large");
    zero_mem(e, rdst, n);
}

/* ---------------- integers ---------------- */

VPRIV codegen_value a64w_bin(codegen_context *e, int op, int size, bool sgn,
                             codegen_value a, codegen_value b)
{
    int ra = toreg(e, &a), rb = toreg(e, &b), x = size == 8, code;

    switch (op) {
    case lex::LEX_TOKEN_PLUS:
        code = A64_OP_ADD;
        break;
    case lex::LEX_TOKEN_MINUS:
        code = A64_OP_SUB;
        break;
    case lex::LEX_TOKEN_AMPERSAND:
        code = A64_OP_AND;
        break;
    case lex::LEX_TOKEN_PIPE:
        code = A64_OP_ORR;
        break;
    case lex::LEX_TOKEN_CARET:
        code = A64_OP_EOR;
        break;
    case lex::LEX_TOKEN_STAR:
        a64_record_emit_four_registers(e, A64_OP_MADD, x, ra, ra, rb, ZR);
        tfree(e, rb);
        return a;
    case lex::LEX_TOKEN_SLASH:
        code = A64_OP_UDIV;
        if (sgn)
            code = A64_OP_SDIV;
        break;
    case lex::LEX_TOKEN_PERCENT: {
        int quotient = treg(e), divide = A64_OP_UDIV;

        if (sgn)
            divide = A64_OP_SDIV;
        a64_record_emit_three_registers(e, divide, x, quotient, ra, rb);
        a64_record_emit_four_registers(e, A64_OP_MSUB, x, ra, quotient, rb, ra);
        tfree(e, quotient), tfree(e, rb);
        return a;
    }
    case lex::LEX_TOKEN_LESS_LESS:
        code = A64_OP_LSLV;
        break;
    case lex::LEX_TOKEN_GREATER_GREATER:
        code = A64_OP_LSRV;
        if (sgn)
            code = A64_OP_ASRV;
        break;
    default:
        a64w_bail(e, "bin: operator");
    }
    a64_record_emit_three_registers(e, code, x, ra, ra, rb);
    tfree(e, rb);
    return a;
}

VPRIV codegen_value a64w_un(codegen_context *e, int op, int size,
                            codegen_value a)
{
    int r = toreg(e, &a), code = A64_OP_ORN;

    if (op == lex::LEX_TOKEN_MINUS)
        code = A64_OP_SUB;
    else if (op != lex::LEX_TOKEN_TILDE)
        a64w_bail(e, "un: operator");
    a64_record_emit_three_registers(e, code, size == 8, r, ZR, r);
    return a;
}

VPRIV void a64w_ext(codegen_context *e, int r, int from, bool sgn)
{
    if (from < 8)
        extend(e, r, r, from, sgn);
}

VPRIV codegen_value a64w_cmp(codegen_context *e, int op, int size, bool sgn,
                             codegen_value a, codegen_value b)
{
    int condition = emit_cmp(e, op, size == 8, sgn, &a, &b);

    val_free(e, &a), val_free(e, &b);
    int r = treg(e);
    a64_record_emit_condition_set(e, r, condition);
    return codegen_value_register(r);
}

VPRIV codegen_value a64w_umulhi(codegen_context *e, codegen_value a,
                                codegen_value b)
{
    int ra = toreg(e, &a), rb = toreg(e, &b);

    a64_record_emit_three_registers(e, A64_OP_UMULH, 1, ra, ra, rb);
    tfree(e, rb);
    return a;
}

VPRIV codegen_value a64w_smulhi(codegen_context *e, codegen_value a,
                                codegen_value b)
{
    int ra = toreg(e, &a), rb = toreg(e, &b);

    a64_record_emit_three_registers(e, A64_OP_SMULH, 1, ra, ra, rb);
    tfree(e, rb);
    return a;
}

/* an empty asm statement: empty text with unknown effects, which opt.cpp does not cross */
VPRIV void a64w_barrier(codegen_context *e)
{
    a64_record *i = a64_record_emit(e, A64_OP_RAW);

    i->offset = static_cast<int32_t>(e->raw.n);
    i->reference = 0;
    i->condition = 1;
}

/* ---------------- not done: the function is given up ---------------- */

__attribute__((noreturn)) VPRIV void a64w_eh_pads(codegen_context *e)
{
    a64w_bail(e, "eh_pads");
}

__attribute__((noreturn)) VPRIV void
a64w_switch_bitset(codegen_context *e, int r, int size,
                   const em_switch_bitset_recipe *recipe, uint32_t target,
                   uint32_t dflt)
{
    a64w_bail(e, "switch_bitset");
}

__attribute__((noreturn)) VPRIV void
a64w_switch_table(codegen_context *e, int r, int size,
                  const em_switch_case *cases, uint32_t n, uint32_t dflt)
{
    a64w_bail(e, "switch_table");
}

VPRIV codegen_value a64w_wconst(codegen_context *e, i128 v)
{
    a64w_bail(e, "wconst");
}

VPRIV codegen_value a64w_wbitint(codegen_context *e, codegen_value v,
                                 unsigned bits, bool sgn)
{
    a64w_bail(e, "wbitint");
}

VPRIV codegen_value a64w_bigconst(codegen_context *e, cc::ast_qualified_type t,
                                  const uint32_t *words, i128 small)
{
    a64w_bail(e, "bigconst");
}

VPRIV codegen_value a64w_bigbin(codegen_context *e, int op,
                                cc::ast_qualified_type t, codegen_value a,
                                codegen_value b)
{
    a64w_bail(e, "bigbin");
}

VPRIV codegen_value a64w_bigcmp(codegen_context *e, int op,
                                cc::ast_qualified_type t, codegen_value a,
                                codegen_value b)
{
    a64w_bail(e, "bigcmp");
}

VPRIV codegen_value a64w_bigcvt(codegen_context *e, codegen_value v,
                                cc::ast_qualified_type from,
                                cc::ast_qualified_type to)
{
    a64w_bail(e, "bigcvt");
}

VPRIV codegen_value a64w_wbin(codegen_context *e, int op, bool sgn,
                              codegen_value a, codegen_value b)
{
    a64w_bail(e, "wbin");
}

VPRIV codegen_value a64w_wun(codegen_context *e, int op, codegen_value a)
{
    a64w_bail(e, "wun");
}

VPRIV codegen_value a64w_wcmp(codegen_context *e, int op, bool sgn,
                              codegen_value a, codegen_value b)
{
    a64w_bail(e, "wcmp");
}

VPRIV codegen_value a64w_wcvt(codegen_context *e, codegen_value v,
                              cc::ast_qualified_type from,
                              cc::ast_qualified_type to)
{
    a64w_bail(e, "wcvt");
}

VPRIV int a64w_ftreg(codegen_context *e)
{
    a64w_bail(e, "ftreg");
}

VPRIV codegen_value a64w_x86_instruction(codegen_context *e, uint32_t n)
{
    a64w_bail(e, "x86_instruction");
}

__attribute__((noreturn)) VPRIV void a64w_prefetch(codegen_context *e, int r,
                                                   int kind)
{
    a64w_bail(e, "prefetch");
}

VPRIV bool a64w_vector_shuffle(codegen_context *e, const int *bytes, int ra,
                               int rb, const codegen_lvalue *d)
{
    a64w_bail(e, "vector_shuffle");
}

VPRIV bool a64w_vector_convert(codegen_context *e, int ra,
                               cc::ast_qualified_type from,
                               cc::ast_qualified_type to,
                               const codegen_lvalue *d)
{
    (void)e, (void)ra, (void)from, (void)to, (void)d;
    return false; /* (lane by lane) */
}

VPRIV bool a64w_vector_operation(codegen_context *e, int op,
                                 cc::ast_qualified_type vt, bool a_vector,
                                 bool b_vector, int ra, int rb,
                                 const codegen_lvalue *d, bool unary)
{
    a64w_bail(e, "vector_operation");
}

VPRIV codegen_value a64w_fconst(codegen_context *e, uint64_t bits, int size)
{
    a64w_bail(e, "fconst");
}

VPRIV codegen_value a64w_fbin(codegen_context *e, int op,
                              cc::ast_qualified_type t, codegen_value a,
                              codegen_value b)
{
    a64w_bail(e, "fbin");
}

VPRIV codegen_value a64w_fabs(codegen_context *e, cc::ast_qualified_type t,
                              codegen_value a)
{
    a64w_bail(e, "fabs");
}

VPRIV codegen_value a64w_fneg(codegen_context *e, cc::ast_qualified_type t,
                              codegen_value a)
{
    a64w_bail(e, "fneg");
}

VPRIV codegen_value a64w_fsqrt(codegen_context *e, cc::ast_qualified_type t,
                               codegen_value a)
{
    a64w_bail(e, "fsqrt");
}

VPRIV codegen_value a64w_root4(codegen_context *e, codegen_value a)
{
    a64w_bail(e, "root4");
}

VPRIV codegen_value a64w_fcmp(codegen_context *e, int op,
                              cc::ast_qualified_type t, codegen_value a,
                              codegen_value b)
{
    a64w_bail(e, "fcmp");
}

VPRIV codegen_value a64w_cvt(codegen_context *e, codegen_value v,
                             cc::ast_qualified_type from,
                             cc::ast_qualified_type to)
{
    a64w_bail(e, "cvt");
}

__attribute__((noreturn)) VPRIV void a64w_trap(codegen_context *e)
{
    a64w_bail(e, "trap");
}

namespace codegen
{
__attribute__((noreturn)) VPRIV void a64w_debugtrap(codegen_context *e,
                                                    uint32_t immediate)
{
    (void)immediate;
    a64w_bail(e, "debugtrap");
}
} // namespace codegen

__attribute__((noreturn)) VPRIV void a64w_asm(codegen_context *e, uint32_t n)
{
    a64w_bail(e, "asm");
}

VPRIV codegen_value a64w_setjmp(codegen_context *e, int rbuf)
{
    a64w_bail(e, "setjmp");
}

__attribute__((noreturn)) VPRIV void a64w_longjmp(codegen_context *e, int rbuf)
{
    a64w_bail(e, "longjmp");
}

VPRIV codegen_value a64w_frame(codegen_context *e, bool ret, uint32_t level)
{
    a64w_bail(e, "frame");
}

VPRIV codegen_value a64w_bitop(codegen_context *e, int bi, int size,
                               codegen_value a)
{
    a64w_bail(e, "bitop");
}

VPRIV codegen_value a64w_alloca(codegen_context *e, codegen_value n)
{
    a64w_bail(e, "alloca");
}

VPRIV int a64w_tlsaddr(codegen_context *e, uint32_t ref, int model)
{
    a64w_bail(e, "tlsaddr");
}

VPRIV int a64w_atomic(codegen_context *e, int op, int size, int rp, int rv,
                      int rexp)
{
    a64w_bail(e, "atomic");
}

VPRIV int a64w_spget(codegen_context *e)
{
    a64w_bail(e, "spget");
}

__attribute__((noreturn)) VPRIV void a64w_spset(codegen_context *e, int r)
{
    a64w_bail(e, "spset");
}

VPRIV codegen_value a64w_fbits(codegen_context *e, codegen_value v, int size)
{
    a64w_bail(e, "fbits");
}

__attribute__((noreturn)) VPRIV void a64w_jumpr(codegen_context *e, int r)
{
    a64w_bail(e, "jumpr");
}

__attribute__((noreturn)) VPRIV void a64w_named(codegen_context *e,
                                                uint32_t ref)
{
    a64w_bail(e, "named");
}

__attribute__((noreturn)) VPRIV void
a64w_retrec(codegen_context *e, int raddr, const walk_argument *r, uint32_t lbl)
{
    a64w_bail(e, "retrec");
}

VPRIV codegen_value a64w_pcmpstr(codegen_context *e, uint32_t n)
{
    a64w_bail(e, "pcmpstr");
}

__attribute__((noreturn)) VPRIV void a64w_va_start(codegen_context *e, int rap)
{
    a64w_bail(e, "va_start");
}

VPRIV int a64w_va_arg(codegen_context *e, int rap, cc::ast_qualified_type t)
{
    a64w_bail(e, "va_arg");
}

/* true: the walker compiled s; false: the direct generator has to */
VPRIV __attribute__((unused)) bool a64_walker_function_try(codegen_context *e,
                                                           uint32_t s)
{
    if (!e->unit->options->vir_aid.a64_walker ||
        CODEGEN_IS_X64(e->compile_context) || WASM(e->compile_context) ||
        e->unit->options->debug)
        return false;
    int untag = e->volatile_untag_depth;

    e->vir_try = true; /* a failure is recorded, not reported */
    e->vir_failure_reason = nullptr;
    a64w_finished = false;
    a64w_walk_function_emit(e, s);
    e->vir_try = false;
    e->volatile_untag_depth = untag;
    e->function_instance = nullptr;
    e->temporaries_reserved = 0;
    if (e->unit->options->vir_aid.report) {
        const char *result = "ok";

        if (!a64w_finished)
            result = e->vir_failure_reason;
        if (!result)
            result = "out of registers";
        fprintf(stderr, "a64-walker: %.*s: %s\n",
                static_cast<int>(
                    common::intern_ents[e->compile_context->syms[s].name].len),
                common::intern_ents[e->compile_context->syms[s].name].s,
                result);
    }
    return a64w_finished;
}
