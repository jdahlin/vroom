namespace codegen
{
/* vcc code generator, arm64: register names, record emission, FP moves
 * (included at the end of codegen/codegen-internal.h) */

/* ---------------- register names ---------------- */

static inline void a64_register_name_append(common::Tbuf *b, int r, int x)
{
    char *p = nullptr;

    common::vtext_need(b, 4);
    p = b->p + b->n;
    if (x) {
        p[0] = 'x';
    } else {
        p[0] = 'w';
    }
    if (r < 10) [[likely]] {
        p[1] = static_cast<char>('0' + r);
        b->n += 2;
    } else if (r < 31) [[likely]] {
        p[1] = static_cast<char>('0' + r / 10);
        p[2] = static_cast<char>('0' + r % 10);
        b->n += 3;
    } else if (r == Zr) {
        p[1] = 'z', p[2] = 'r';
        b->n += 3;
    } else {
        if (x)
            p[0] = 's', p[1] = 'p', b->n += 2;
        else
            p[1] = 's', p[2] = 'p', b->n += 3;
    }
}

/* ---------------- record emission ---------------- */

static inline A64Record *a64_record_emit(CodegenContext *e, int op)
{
    A64Record *i = nullptr;

    if (e->record_count == e->record_capacity) [[unlikely]] {
        common::job_fail("function too large");
    }
    i = &e->records[e->record_count++];
    memset(i, 0, sizeof(*i));
    i->opcode = static_cast<uint8_t>(op);
    return i;
}

static inline void a64_record_emit_three_registers(CodegenContext *e, int op,
                                                   int x, int rd, int rn,
                                                   int rm)
{
    A64Record *i = nullptr;

    if (!e->is_reachable)
        return;
    i = a64_record_emit(e, op);
    i->size = static_cast<uint8_t>(x), i->rd = static_cast<uint8_t>(rd),
    i->rn = static_cast<uint8_t>(rn), i->rm = static_cast<uint8_t>(rm);
}

static inline void a64_record_emit_three_registers_shifted(
    CodegenContext *e, int op, int x, int rd, int rn, int rm, int kind, int sh)
{
    A64Record *i = nullptr;

    if (!e->is_reachable)
        return;
    i = a64_record_emit(e, op);
    i->size = static_cast<uint8_t>(x), i->rd = static_cast<uint8_t>(rd),
    i->rn = static_cast<uint8_t>(rn), i->rm = static_cast<uint8_t>(rm);
    i->condition = static_cast<uint8_t>(kind),
    i->shift = static_cast<uint8_t>(sh);
}

static inline void a64_record_emit_four_registers(CodegenContext *e, int op,
                                                  int x, int rd, int rn, int rm,
                                                  int ra)
{
    A64Record *i = nullptr;

    if (!e->is_reachable)
        return;
    i = a64_record_emit(e, op);
    i->size = static_cast<uint8_t>(x), i->rd = static_cast<uint8_t>(rd),
    i->rn = static_cast<uint8_t>(rn), i->rm = static_cast<uint8_t>(rm),
    i->ra = static_cast<uint8_t>(ra);
}

static inline void a64_record_emit_immediate(CodegenContext *e, int op, int x,
                                             int rd, int rn, int64_t imm)
{
    A64Record *i = nullptr;

    if (!e->is_reachable)
        return;
    i = a64_record_emit(e, op);
    i->size = static_cast<uint8_t>(x), i->rd = static_cast<uint8_t>(rd),
    i->rn = static_cast<uint8_t>(rn);
    i->immediate = imm;
    if (rn == A64RegisterFrame)
        a64_record_slot_tag(e, i, imm,
                            -1); /* an address: may point just past the end */
}

static inline void a64_record_emit_bitfield(CodegenContext *e, int op, int x,
                                            int rd, int rn, int immr, int imms)
{
    A64Record *i = nullptr;

    if (!e->is_reachable)
        return;
    i = a64_record_emit(e, op);
    i->size = static_cast<uint8_t>(x), i->rd = static_cast<uint8_t>(rd),
    i->rn = static_cast<uint8_t>(rn);
    i->immediate = immr, i->shift = static_cast<uint8_t>(imms);
}

static inline void a64_record_emit_move_immediate(CodegenContext *e, int x,
                                                  int rd, int64_t v)
{
    a64_record_emit_immediate(e, A64OpMovi, x, rd, 0, v);
}
static inline void a64_record_emit_move(CodegenContext *e, int x, int rd,
                                        int rn)
{
    if (rd != rn)
        a64_record_emit_three_registers(e, A64OpMov, x, rd, rn, 0);
}

static inline void a64_record_emit_condition_set(CodegenContext *e, int rd,
                                                 int cond)
{
    A64Record *i = nullptr;

    if (!e->is_reachable)
        return;
    i = a64_record_emit(e, A64OpCsinc);
    i->size = 0, i->rd = static_cast<uint8_t>(rd), i->rn = Zr, i->rm = Zr,
    i->condition = static_cast<uint8_t>(cond ^ 1);
}

/* the last record is `cset v.r, cond` (nothing since, no label: the flags still say it): cond, else -1.
 * The value is then 0/1 already, and a test of it can use the flags. */
static inline int a64_record_condition_set_last(CodegenContext *e,
                                                const CodegenValue *v)
{
    const A64Record *i = nullptr;

    if (v->kind != CodegenValueRegister || !e->is_reachable ||
        !e->record_count || e->unit->options->opt < 1)
        return -1;
    i = &e->records[e->record_count - 1];
    if (i->opcode != A64OpCsinc || i->rn != Zr || i->rm != Zr ||
        i->rd != v->register_number)
        return -1;
    return i->condition ^ 1;
}

static inline void a64_record_emit_memory(CodegenContext *e, int op, int sz,
                                          int ext, int rd, int base,
                                          int64_t off)
{
    A64Record *i = nullptr;

    if (!e->is_reachable)
        return;
    i = a64_record_emit(e, op);
    i->size = static_cast<uint8_t>(sz),
    i->condition = static_cast<uint8_t>(ext), i->rd = static_cast<uint8_t>(rd),
    i->rn = static_cast<uint8_t>(base);
    i->immediate = off;
    if (base == A64RegisterFrame)
        a64_record_slot_tag(e, i, off, static_cast<int64_t>(1) << sz);
}

static inline void a64_record_emit_symbol(CodegenContext *e, int op, int sz,
                                          int ext, int rd, int rn, uint32_t ref,
                                          int64_t off)
{
    A64Record *i = nullptr;

    if (!e->is_reachable)
        return;
    i = a64_record_emit(e, op);
    i->size = static_cast<uint8_t>(sz),
    i->condition = static_cast<uint8_t>(ext), i->rd = static_cast<uint8_t>(rd),
    i->rn = static_cast<uint8_t>(rn);
    i->reference = ref, i->offset = static_cast<int32_t>(off);
}

/* ---------------- floating point ---------------- */

/*
 * float and double values live in general registers as their bit patterns
 * (a float zero-extended); an operation moves them to the scratch FP/SIMD
 * registers v16-v18 with fmov, works there and moves the result back.  So
 * registers, spills, loads, stores and calls stay integer code.  Constants
 * are folded with the host's IEEE arithmetic.  long double is double on
 * Darwin; _Float16 and 128-bit long double are not supported.
 */
static inline void a64_record_emit_word(CodegenContext *e, uint32_t w)
{
    if (e->is_reachable)
        a64_record_emit(e, A64OpWord)->immediate = w;
}

static inline uint32_t a64_word_fmov_to_vector(int d, int vr, int r)
{
    return (d ? 0x9e670000u : 0x1e270000u) | static_cast<unsigned>(r) << 5 |
           static_cast<unsigned>(vr);
} /* fmov v, x/w */
static inline uint32_t a64_word_fmov_from_vector(int d, int r, int vr)
{
    return (d ? 0x9e660000u : 0x1e260000u) | static_cast<unsigned>(vr) << 5 |
           static_cast<unsigned>(r);
} /* fmov x/w, v */

/* fmov v<vr>.d[1], x<r> / fmov x<r>, v<vr>.d[1] */
static inline uint32_t a64_word_fmov_high_to_vector(int vr, int r)
{
    return 0x9eaf0000u | static_cast<unsigned>(r) << 5 |
           static_cast<unsigned>(vr);
}
static inline uint32_t a64_word_fmov_high_from_vector(int r, int vr)
{
    return 0x9eae0000u | static_cast<unsigned>(vr) << 5 |
           static_cast<unsigned>(r);
}

/*
 * VCC_REC_STATS: what each record clean-up pass of a64_function_finish does, per TU, for the
 * functions that came through VIR's lowering and through the direct emitter (opt.c rp_snap,
 * rp_count, rp_print).  The names are those of doc/quality/VIR-MIGRATION.md's table.
 */
enum {
    A64RecordPassFunction, /* the functions that reached the clean-ups (-O1 and up) */
    A64RecordPassUnreachable,
    A64RecordPassFallthrough,
    A64RecordPassLiveness,
    A64RecordPassSpillPairs,
    A64RecordPassCopiesFirst,
    A64RecordPassSlots,
    A64RecordPassExtensions,
    A64RecordPassCopiesSecond,
    A64RecordPassDead,
    A64RecordPassFold,
    A64RecordPassFlags,
    A64RecordPassRegistersUsed,
    A64RecordPassJumpTablesExpand,
    A64RecordPassFrameless,
    A64RecordPassTailExpand,
    A64RecordPassFrameRewrite,
    A64RecordPassTestBranchRelax,
    A64RecordPassCount
};
VPRIV void rp_snap(CodegenContext *e);
VPRIV void rp_count(CodegenContext *e, int pass);
VPRIV void rp_print(CodegenUnit *E);
/* a counter increment behind the statistics flag: without the switch, one untaken branch */
#define A64_RECORD_PASS_BEGIN(e)                                               \
    do {                                                                       \
        if (e->unit->record_statistics) [[unlikely]]                           \
            rp_snap(e);                                                        \
    } while (0)
#define A64_RECORD_PASS_END(e, p)                                              \
    do {                                                                       \
        if (e->unit->record_statistics) [[unlikely]]                           \
            rp_count(e, p);                                                    \
    } while (0)
} // namespace codegen
