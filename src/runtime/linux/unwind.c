/*
 * unwind.c: vcc's stack unwinder for x86-64 Linux, so that a program built by
 * vcc needs neither libgcc_eh, libgcc_s nor libunwind.
 *
 * Written from the DWARF 5 standard (call frame information, 6.4; expressions,
 * 2.5) and the Itanium C++ ABI's "Exception Handling" chapter (level I, the
 * _Unwind_* interface, which libc++abi and libstdc++ call) and the pointer
 * encodings of the Linux Standard Base's .eh_frame.  No libgcc or LLVM source.
 *
 *   - frames come from the loaded objects' PT_GNU_EH_FRAME (dl_iterate_phdr,
 *     binary search over .eh_frame_hdr) and from __register_frame (the images
 *     vtest loads);
 *   - the call frame instructions are run for the pc, giving the rule for the
 *     CFA and for each of the 17 registers DWARF numbers on x86-64;
 *   - _Unwind_RaiseException searches (phase 1: personality routines asked
 *     whether a frame handles the exception), then unwinds (phase 2: they
 *     install cleanups and the handler); _Unwind_Resume continues phase 2,
 *     _Unwind_ForcedUnwind is phase 2 with a stop function;
 *   - __gcc_personality_v0 runs a C frame's cleanups (-fexceptions).
 *
 * The entry points are assembly (unwind-x86_64.S): each stores the registers
 * of its caller as they are on return into an array and calls the C function
 * here, so the unwinder never needs call frame information for itself.
 */

typedef unsigned char u8;
typedef unsigned short u16;
typedef unsigned int u32;
typedef unsigned long u64;
typedef signed char s8;
typedef short s16;
typedef int s32;
typedef long s64;
typedef unsigned long uptr;

#define VHIDDEN __attribute__((visibility("hidden")))

enum {
    NREG =
        17, /* DWARF registers 0-15 as the ABI numbers them, 16 the return address */
    SP_REG = 7,
    RA_REG = 16
};

/* _Unwind_Reason_Code and _Unwind_Action (Itanium ABI 1.1.1, 1.2) */
enum {
    URC_NO_REASON = 0,
    URC_FOREIGN_EXCEPTION_CAUGHT = 1,
    URC_FATAL_PHASE2_ERROR = 2,
    URC_FATAL_PHASE1_ERROR = 3,
    URC_NORMAL_STOP = 4,
    URC_END_OF_STACK = 5,
    URC_HANDLER_FOUND = 6,
    URC_INSTALL_CONTEXT = 7,
    URC_CONTINUE_UNWIND = 8
};
enum {
    UA_SEARCH_PHASE = 1,
    UA_CLEANUP_PHASE = 2,
    UA_HANDLER_FRAME = 4,
    UA_FORCE_UNWIND = 8,
    UA_END_OF_STACK = 16
};

struct _Unwind_Exception {
    u64 exception_class;
    void (*exception_cleanup)(int reason, struct _Unwind_Exception *e);
    u64 private_1; /* forced unwind: the stop function */
    u64 private_2; /* search: the handler's CFA; forced unwind: the stop argument */
} __attribute__((aligned(16)));

/*
 * The registers of one frame as they are when it is running its call (the
 * registers of the frame's caller after the callee's return), the frame's CFA
 * once its rules are known, and what its FDE says.  gr first: the assembly
 * reads and writes it by offset (rsp at 56, the return address at 128).
 */
struct _Unwind_Context {
    uptr gr[NREG];
    uptr cfa;
    const u8 *lsda;
    uptr start;
    int exact; /* gr[RA_REG] is the pc itself, not a return address: after a signal frame */
};
typedef struct _Unwind_Context Context;
typedef struct _Unwind_Exception Exception;

typedef int (*Personality)(int version, int actions, u64 exception_class,
                           Exception *e, Context *c);
typedef int (*StopFunction)(int version, int actions, u64 exception_class,
                            Exception *e, Context *c, void *argument);

/* ---- reading ---- */

static u16 read16(const u8 *p)
{
    u16 v;
    __builtin_memcpy(&v, p, 2);
    return v;
}

static u32 read32(const u8 *p)
{
    u32 v;
    __builtin_memcpy(&v, p, 4);
    return v;
}

static u64 read64(const u8 *p)
{
    u64 v;
    __builtin_memcpy(&v, p, 8);
    return v;
}

static u64 read_uleb(const u8 **pp)
{
    const u8 *p = *pp;
    u64 v = 0;
    unsigned shift = 0;
    u8 b;

    do {
        b = *p++;
        if (shift < 64)
            v |= (u64)(b & 0x7f) << shift;
        shift += 7;
    } while (b & 0x80);
    *pp = p;
    return v;
}

static s64 read_sleb(const u8 **pp)
{
    const u8 *p = *pp;
    s64 v = 0;
    unsigned shift = 0;
    u8 b;

    do {
        b = *p++;
        if (shift < 64)
            v |= (s64)(b & 0x7f) << shift;
        shift += 7;
    } while (b & 0x80);
    if (shift < 64 && (b & 0x40))
        v |= -((s64)1 << shift);
    *pp = p;
    return v;
}

/*
 * A pointer in the encoding of .eh_frame (DW_EH_PE_*): the low nibble the
 * format, bits 4-6 what it is relative to, bit 7 an indirection.  Returns 0
 * for a format this does not know.  DW_EH_PE_omit (0xff) reads nothing.
 */
static int read_encoded(u8 enc, const u8 **pp, uptr data_base, uptr func_base,
                        uptr *out)
{
    const u8 *p = *pp;
    const u8 *field;
    uptr v;

    *out = 0;
    if (enc == 0xff)
        return 1;
    if ((enc & 0x70) == 0x50)
        p = (const u8 *)(((uptr)p + 7) & ~(uptr)7); /* aligned */
    field = p;
    switch (enc & 0x0f) {
    case 0x00:
        v = read64(p);
        p += 8;
        break;
    case 0x01:
        v = read_uleb(&p);
        break;
    case 0x02:
        v = read16(p);
        p += 2;
        break;
    case 0x03:
        v = read32(p);
        p += 4;
        break;
    case 0x04:
        v = read64(p);
        p += 8;
        break;
    case 0x09:
        v = (uptr)read_sleb(&p);
        break;
    case 0x0a:
        v = (uptr)(s64)(s16)read16(p);
        p += 2;
        break;
    case 0x0b:
        v = (uptr)(s64)(s32)read32(p);
        p += 4;
        break;
    case 0x0c:
        v = read64(p);
        p += 8;
        break;
    default:
        return 0;
    }
    switch (enc & 0x70) {
    case 0x00:
        break;
    case 0x10:
        v += (uptr)field;
        break;
    case 0x30:
        v += data_base;
        break;
    case 0x40:
        v += func_base;
        break;
    case 0x20: /* textrel: no text base on this target */
    case 0x50:
        break;
    default:
        return 0;
    }
    if (enc & 0x80)
        v = *(const uptr *)v;
    *pp = p;
    *out = v;
    return 1;
}

/* ---- CIE and FDE ---- */

typedef struct {
    const u8 *insn, *insn_end;
    u64 code_align;
    s64 data_align;
    u8 fde_enc;  /* 'R' */
    u8 lsda_enc; /* 'L', 0xff when the CIE has none */
    u8 signal;   /* 'S' */
    u8 has_z;
    unsigned ra_column; /* the register that holds the return address */
    uptr personality;   /* 'P' */
} Cie;

typedef struct {
    Cie cie;
    const u8 *insn, *insn_end;
    uptr start, range;
    const u8 *lsda;
} Fde;

/* the entry after e, or null at the terminator */
static const u8 *entry_end(const u8 *e)
{
    u32 len = read32(e);

    if (len == 0)
        return 0;
    if (len == 0xffffffffu)
        return e + 12 + read64(e + 4);
    return e + 4 + len;
}

/* e is a CIE's length field */
static int cie_parse(const u8 *e, Cie *c)
{
    const u8 *end = entry_end(e);
    const u8 *p, *aug, *aug_end;
    u32 len = read32(e);
    u8 version;

    if (!end)
        return 0;
    p = e + 4;
    if (len == 0xffffffffu)
        p = e + 12;
    p += 4; /* the id, 0 */
    version = *p++;
    aug = p;
    while (*p)
        p++;
    p++;
    c->has_z = aug[0] == 'z';
    c->fde_enc = 0;
    c->lsda_enc = 0xff;
    c->signal = 0;
    c->personality = 0;
    c->code_align = read_uleb(&p);
    c->data_align = read_sleb(&p);
    if (version == 1) {
        c->ra_column = *p++;
    } else {
        c->ra_column = (unsigned)read_uleb(&p);
    }
    if (c->has_z) {
        u64 n = read_uleb(&p);
        aug_end = p + n;
        for (const u8 *a = aug + 1; *a; a++) {
            if (*a == 'R') {
                c->fde_enc = *p++;
            } else if (*a == 'L') {
                c->lsda_enc = *p++;
            } else if (*a == 'P') {
                u8 enc = *p++;

                if (!read_encoded(enc, &p, 0, 0, &c->personality))
                    return 0;
            } else if (*a == 'S') {
                c->signal = 1;
            } else {
                break; /* the rest is skipped through the length */
            }
        }
        p = aug_end;
    }
    c->insn = p;
    c->insn_end = end;
    return 1;
}

/* e is an FDE's length field; fails for a CIE */
static int fde_parse(const u8 *e, Fde *f)
{
    const u8 *end = entry_end(e);
    const u8 *idpos, *p;
    u32 id;
    uptr v;

    if (!end)
        return 0;
    idpos = e + 4;
    if (read32(e) == 0xffffffffu)
        idpos = e + 12;
    id = read32(idpos);
    if (id == 0)
        return 0;
    if (!cie_parse(idpos - id, &f->cie))
        return 0;
    p = idpos + 4;
    if (!read_encoded(f->cie.fde_enc, &p, 0, 0, &f->start))
        return 0;
    if (!read_encoded(f->cie.fde_enc & 0x0f, &p, 0, 0, &f->range))
        return 0;
    f->lsda = 0;
    if (f->cie.has_z) {
        u64 n = read_uleb(&p);
        const u8 *q = p;

        p += n;
        if (f->cie.lsda_enc != 0xff) {
            if (!read_encoded(f->cie.lsda_enc, &q, 0, f->start, &v))
                return 0;
            f->lsda = (const u8 *)v;
        }
    }
    f->insn = p;
    f->insn_end = end;
    return 1;
}

/* the FDE of pc in an .eh_frame section, by walking it */
static int walk_eh_frame(const u8 *e, uptr pc, Fde *out)
{
    for (; e; e = entry_end(e)) {
        if (fde_parse(e, out) && pc >= out->start &&
            pc - out->start < out->range)
            return 1;
    }
    return 0;
}

/* .eh_frame_hdr: version 1, three encodings, then a sorted table */
static int hdr_find(const u8 *hdr, uptr pc, Fde *out)
{
    const u8 *p = hdr + 4;
    uptr eh_frame, count;
    u8 count_enc, table_enc;

    if (hdr[0] != 1)
        return 0;
    count_enc = hdr[2];
    table_enc = hdr[3];
    if (!read_encoded(hdr[1], &p, (uptr)hdr, 0, &eh_frame))
        return 0;
    if (count_enc == 0xff || table_enc != 0x3b)
        return walk_eh_frame((const u8 *)eh_frame, pc, out);
    if (!read_encoded(count_enc, &p, (uptr)hdr, 0, &count))
        return 0;
    /* pairs of 32-bit offsets from hdr: the function's start, its FDE */
    uptr lo = 0, hi = count;

    while (lo < hi) {
        uptr mid = lo + (hi - lo) / 2;
        const u8 *ent = p + mid * 8;
        uptr start = (uptr)hdr + (uptr)(s64)(s32)read32(ent);

        if (start <= pc)
            lo = mid + 1;
        else
            hi = mid;
    }
    if (lo == 0)
        return 0;
    const u8 *ent = p + (lo - 1) * 8;
    const u8 *fde = (const u8 *)((uptr)hdr + (uptr)(s64)(s32)read32(ent + 4));

    if (!fde_parse(fde, out))
        return 0;
    return pc >= out->start && pc - out->start < out->range;
}

/* frames registered by __register_frame (images loaded by a program of ours) */
enum { REGISTERED_MAX = 256 };
static const u8 *registered[REGISTERED_MAX];
static int registered_count;
static int registered_lock;

static void lock_take(void)
{
    while (__atomic_exchange_n(&registered_lock, 1, __ATOMIC_ACQUIRE))
        ;
}

static void lock_drop(void)
{
    __atomic_store_n(&registered_lock, 0, __ATOMIC_RELEASE);
}

VHIDDEN void vcc_unwind_register(const u8 *begin)
{
    if (!begin || read32(begin) == 0)
        return;
    lock_take();
    if (registered_count == REGISTERED_MAX)
        __builtin_trap(); /* (a frame no lookup can find would unwind wrongly: stop here) */
    registered[registered_count++] = begin;
    lock_drop();
}

VHIDDEN void vcc_unwind_deregister(const u8 *begin)
{
    lock_take();
    for (int i = 0; i < registered_count; i++) {
        if (registered[i] == begin) {
            registered[i] = registered[--registered_count];
            break;
        }
    }
    lock_drop();
}

void __register_frame(void *begin)
{
    vcc_unwind_register(begin);
}

void __deregister_frame(void *begin)
{
    vcc_unwind_deregister(begin);
}

void __register_frame_info(const void *begin, void *object)
{
    (void)object;
    vcc_unwind_register(begin);
}

void *__deregister_frame_info(const void *begin)
{
    vcc_unwind_deregister(begin);
    return 0;
}

/* glibc's and musl's loader interface */
struct phdr64 {
    u32 type, flags;
    u64 offset, vaddr, paddr, filesz, memsz, align;
};
struct dl_phdr_info {
    uptr addr;
    const char *name;
    const struct phdr64 *phdr;
    u16 phnum;
};
int dl_iterate_phdr(int (*callback)(struct dl_phdr_info *, unsigned long,
                                    void *),
                    void *data);

struct find_state {
    uptr pc;
    Fde *fde;
};

static int find_callback(struct dl_phdr_info *info, unsigned long size,
                         void *data)
{
    struct find_state *s = data;
    const u8 *hdr = 0;
    int inside = 0;

    (void)size;
    for (unsigned i = 0; i < info->phnum; i++) {
        const struct phdr64 *ph = &info->phdr[i];

        if (ph->type == 1 /* PT_LOAD */ && s->pc >= info->addr + ph->vaddr &&
            s->pc - (info->addr + ph->vaddr) < ph->memsz)
            inside = 1;
        else if (ph->type == 0x6474e550 /* PT_GNU_EH_FRAME */)
            hdr = (const u8 *)(info->addr + ph->vaddr);
    }
    if (!inside || !hdr)
        return 0;
    return hdr_find(hdr, s->pc, s->fde);
}

static int fde_find(uptr pc, Fde *out)
{
    struct find_state s = {pc, out};

    lock_take();
    for (int i = 0; i < registered_count; i++) {
        if (walk_eh_frame(registered[i], pc, out)) {
            lock_drop();
            return 1;
        }
    }
    lock_drop();
    return dl_iterate_phdr(find_callback, &s);
}

/* ---- DWARF expressions (the few operations call frame information uses) ---- */

static int expr_eval(const u8 *block, const uptr *gr, uptr initial,
                     int has_initial, uptr *result)
{
    u64 st[16];
    int sp = 0;
#define PUSH(v)                                                                \
    do {                                                                       \
        if (sp >= 16)                                                          \
            return 0;                                                          \
        st[sp++] = (v);                                                        \
    } while (0)
    u64 len = read_uleb(&block);
    const u8 *p = block, *end = block + len;

    if (has_initial)
        st[sp++] = initial;
    while (p < end) {
        u8 op = *p++;

        if (op >= 0x30 && op <= 0x4f) { /* lit0-lit31 */
            PUSH(op - 0x30);
        } else if (op >= 0x70 && op <= 0x8f) { /* breg0-breg31 */
            s64 off = read_sleb(&p);

            if (op - 0x70 >= NREG)
                return 0;
            PUSH(gr[op - 0x70] + (uptr)off);
        } else {
            switch (op) {
            case 0x06: /* deref */
                if (sp < 1)
                    return 0;
                st[sp - 1] = *(const u64 *)st[sp - 1];
                break;
            case 0x08:
                PUSH(*p++);
                break;
            case 0x09:
                PUSH((u64)(s64)(s8)*p++);
                break;
            case 0x0a:
                PUSH(read16(p));
                p += 2;
                break;
            case 0x0b:
                PUSH((u64)(s64)(s16)read16(p));
                p += 2;
                break;
            case 0x0c:
                PUSH(read32(p));
                p += 4;
                break;
            case 0x0d:
                PUSH((u64)(s64)(s32)read32(p));
                p += 4;
                break;
            case 0x0e:
            case 0x0f:
                PUSH(read64(p));
                p += 8;
                break;
            case 0x10:
                PUSH(read_uleb(&p));
                break;
            case 0x11:
                PUSH((u64)read_sleb(&p));
                break;
            case 0x12: /* dup */
                if (sp < 1)
                    return 0;
                {
                    u64 top = st[sp - 1];

                    PUSH(top);
                }
                break;
            case 0x13: /* drop */
                if (sp < 1)
                    return 0;
                sp--;
                break;
            case 0x1a: /* and */
            case 0x1c: /* minus */
            case 0x21: /* or */
            case 0x22: /* plus */
            case 0x24: /* shl */
            case 0x25: /* shr */
            case 0x26: /* shra */
            case 0x27: /* xor */
                if (sp < 2)
                    return 0;
                sp--;
                if (op == 0x1a)
                    st[sp - 1] &= st[sp];
                else if (op == 0x1c)
                    st[sp - 1] -= st[sp];
                else if (op == 0x21)
                    st[sp - 1] |= st[sp];
                else if (op == 0x22)
                    st[sp - 1] += st[sp];
                else if (op == 0x24)
                    st[sp - 1] <<= (st[sp] & 63);
                else if (op == 0x25)
                    st[sp - 1] >>= (st[sp] & 63);
                else if (op == 0x26)
                    st[sp - 1] = (u64)((s64)st[sp - 1] >> (st[sp] & 63));
                else
                    st[sp - 1] ^= st[sp];
                break;
            case 0x23: /* plus_uconst */
                if (sp < 1)
                    return 0;
                st[sp - 1] += read_uleb(&p);
                break;
            case 0x92: { /* bregx */
                u64 reg = read_uleb(&p);
                s64 off = read_sleb(&p);

                if (reg >= NREG)
                    return 0;
                PUSH(gr[reg] + (uptr)off);
                break;
            }
            default:
                return 0;
            }
        }
    }
    if (sp < 1)
        return 0;
    *result = st[sp - 1];
    return 1;
}
#undef PUSH

/* ---- call frame instructions ---- */

enum {
    RULE_UNSPEC,
    RULE_UNDEF,
    RULE_SAME,
    RULE_OFFSET,     /* saved at CFA + value */
    RULE_VAL_OFFSET, /* is CFA + value */
    RULE_REG,        /* saved in register value */
    RULE_EXPR,       /* saved at the address the expression gives (value: it) */
    RULE_VAL_EXPR
};

typedef struct {
    int kind;
    s64 value;
} Rule;

typedef struct {
    Rule reg[NREG];
    int cfa_expr_given;
    unsigned cfa_reg;
    s64 cfa_offset;
    const u8 *cfa_expr;
} Frame;

static void rule_set(Frame *f, u64 reg, int kind, s64 value)
{
    if (reg < NREG) {
        f->reg[reg].kind = kind;
        f->reg[reg].value = value;
    }
}

/*
 * Run the instructions in [p, end) until the location passes pc.  initial is
 * the CIE's table (what DW_CFA_restore goes back to), null while running the
 * CIE's own instructions.
 */
static int cfi_run(const u8 *p, const u8 *end, const Cie *cie, uptr pc,
                   uptr loc, Frame *f, const Frame *initial)
{
    Frame saved[32];
    int depth = 0;
    s64 da = cie->data_align;
    u64 ca = cie->code_align;

    while (p < end) {
        u8 op = *p++;
        u8 hi = op & 0xc0, lo = op & 0x3f;
        uptr next;
        u64 reg, reg2;
        s64 off;

        if (hi == 0x40) {
            next = loc + lo * ca;
            if (next > pc)
                return 1;
            loc = next;
            continue;
        }
        if (hi == 0x80) {
            off = (s64)read_uleb(&p) * da;
            rule_set(f, lo, RULE_OFFSET, off);
            continue;
        }
        if (hi == 0xc0) {
            if (lo < NREG) {
                if (initial) {
                    f->reg[lo] = initial->reg[lo];
                } else {
                    f->reg[lo].kind = RULE_UNSPEC;
                    f->reg[lo].value = 0;
                }
            }
            continue;
        }
        switch (op) {
        case 0x00: /* nop */
            break;
        case 0x01: /* set_loc */
            if (!read_encoded(cie->fde_enc, &p, 0, 0, &next))
                return 1;
            if (next > pc)
                return 1;
            loc = next;
            break;
        case 0x02:
            next = loc + *p++ * ca;
            if (next > pc)
                return 1;
            loc = next;
            break;
        case 0x03:
            next = loc + read16(p) * ca;
            p += 2;
            if (next > pc)
                return 1;
            loc = next;
            break;
        case 0x04:
            next = loc + read32(p) * ca;
            p += 4;
            if (next > pc)
                return 1;
            loc = next;
            break;
        case 0x05: /* offset_extended */
            reg = read_uleb(&p);
            off = (s64)read_uleb(&p) * da;
            rule_set(f, reg, RULE_OFFSET, off);
            break;
        case 0x06: /* restore_extended */
            reg = read_uleb(&p);
            if (reg < NREG) {
                if (initial) {
                    f->reg[reg] = initial->reg[reg];
                } else {
                    f->reg[reg].kind = RULE_UNSPEC;
                    f->reg[reg].value = 0;
                }
            }
            break;
        case 0x07: /* undefined */
            rule_set(f, read_uleb(&p), RULE_UNDEF, 0);
            break;
        case 0x08: /* same_value */
            rule_set(f, read_uleb(&p), RULE_SAME, 0);
            break;
        case 0x09: /* register */
            reg = read_uleb(&p);
            reg2 = read_uleb(&p);
            rule_set(f, reg, RULE_REG, (s64)reg2);
            break;
        case 0x0a: /* remember_state */
            if (depth == 32)
                return 0; /* (more nested saves than a table of rows: not a wrong row) */
            saved[depth++] = *f;
            break;
        case 0x0b: /* restore_state */
            if (depth > 0)
                *f = saved[--depth];
            break;
        case 0x0c: /* def_cfa */
            f->cfa_reg = (unsigned)read_uleb(&p);
            f->cfa_offset = (s64)read_uleb(&p);
            f->cfa_expr_given = 0;
            break;
        case 0x0d: /* def_cfa_register */
            f->cfa_reg = (unsigned)read_uleb(&p);
            f->cfa_expr_given = 0;
            break;
        case 0x0e: /* def_cfa_offset */
            f->cfa_offset = (s64)read_uleb(&p);
            break;
        case 0x0f: { /* def_cfa_expression */
            const u8 *block = p;
            u64 n = read_uleb(&p);

            f->cfa_expr = block;
            f->cfa_expr_given = 1;
            p += n;
            break;
        }
        case 0x10:   /* expression */
        case 0x16: { /* val_expression */
            const u8 *block;
            u64 n;

            reg = read_uleb(&p);
            block = p;
            n = read_uleb(&p);
            if (op == 0x10)
                rule_set(f, reg, RULE_EXPR, (s64)(uptr)block);
            else
                rule_set(f, reg, RULE_VAL_EXPR, (s64)(uptr)block);
            p += n;
            break;
        }
        case 0x11: /* offset_extended_sf */
            reg = read_uleb(&p);
            off = read_sleb(&p) * da;
            rule_set(f, reg, RULE_OFFSET, off);
            break;
        case 0x12: /* def_cfa_sf */
            f->cfa_reg = (unsigned)read_uleb(&p);
            f->cfa_offset = read_sleb(&p) * da;
            f->cfa_expr_given = 0;
            break;
        case 0x13: /* def_cfa_offset_sf */
            f->cfa_offset = read_sleb(&p) * da;
            break;
        case 0x14: /* val_offset */
            reg = read_uleb(&p);
            off = (s64)read_uleb(&p) * da;
            rule_set(f, reg, RULE_VAL_OFFSET, off);
            break;
        case 0x15: /* val_offset_sf */
            reg = read_uleb(&p);
            off = read_sleb(&p) * da;
            rule_set(f, reg, RULE_VAL_OFFSET, off);
            break;
        case 0x2e: /* GNU_args_size */
            (void)read_uleb(&p);
            break;
        case 0x2f: /* GNU_negative_offset_extended */
            reg = read_uleb(&p);
            off = -(s64)read_uleb(&p) * da;
            rule_set(f, reg, RULE_OFFSET, off);
            break;
        default:
            return 1; /* an operation this does not know: keep what there is */
        }
    }
    return 1;
}

/* ---- frames ---- */

typedef struct {
    Fde fde;
    Frame frame;
} FrameInfo;

/*
 * The rules of the frame c is in: finds its FDE (by the pc, or by the return
 * address minus one, which is inside the call), runs the instructions and
 * sets c's CFA, language data and region start.  0 at a pc no table covers.
 */
static int frame_state(Context *c, FrameInfo *fi)
{
    uptr ip = c->gr[RA_REG];
    uptr pc = ip;
    Frame initial;

    c->cfa = 0;
    c->lsda = 0;
    c->start = 0;
    if (!ip)
        return 0;
    if (!c->exact)
        pc = ip - 1;
    if (!fde_find(pc, &fi->fde))
        return 0;
    for (int i = 0; i < NREG; i++) {
        initial.reg[i].kind = RULE_UNSPEC;
        initial.reg[i].value = 0;
    }
    initial.cfa_expr_given = 0;
    initial.cfa_reg = SP_REG;
    initial.cfa_offset = 8;
    initial.cfa_expr = 0;
    if (!cfi_run(fi->fde.cie.insn, fi->fde.cie.insn_end, &fi->fde.cie, ~(uptr)0,
                 fi->fde.start, &initial, 0))
        return 0;
    fi->frame = initial;
    if (!cfi_run(fi->fde.insn, fi->fde.insn_end, &fi->fde.cie, pc,
                 fi->fde.start, &fi->frame, &initial))
        return 0;
    if (fi->frame.cfa_expr_given) {
        uptr v;

        if (!expr_eval(fi->frame.cfa_expr, c->gr, 0, 0, &v))
            return 0;
        c->cfa = v;
    } else {
        if (fi->frame.cfa_reg >= NREG)
            return 0;
        c->cfa = c->gr[fi->frame.cfa_reg] + (uptr)fi->frame.cfa_offset;
    }
    c->lsda = fi->fde.lsda;
    c->start = fi->fde.start;
    return 1;
}

/*
 * The context of the frame's caller.  1 on success, 0 at the outermost frame
 * (the return address undefined or null), -1 when a rule cannot be applied.
 */
static int frame_step(const Context *c, const FrameInfo *fi, Context *out)
{
    const Frame *f = &fi->frame;
    uptr cfa = c->cfa;

    unsigned column = fi->fde.cie.ra_column;

    if (column >= NREG)
        return -1;
    *out = *c;
    out->cfa = 0;
    out->lsda = 0;
    out->start = 0;
    out->exact = fi->fde.cie.signal;
    for (int r = 0; r < NREG; r++) {
        const Rule *ru = &f->reg[r];
        uptr a;

        switch (ru->kind) {
        case RULE_OFFSET:
            out->gr[r] = *(const uptr *)(cfa + (uptr)ru->value);
            break;
        case RULE_VAL_OFFSET:
            out->gr[r] = cfa + (uptr)ru->value;
            break;
        case RULE_REG:
            if ((u64)ru->value >= NREG)
                return -1;
            out->gr[r] = c->gr[ru->value];
            break;
        case RULE_EXPR:
            if (!expr_eval((const u8 *)(uptr)ru->value, c->gr, cfa, 1, &a))
                return -1;
            out->gr[r] = *(const uptr *)a;
            break;
        case RULE_VAL_EXPR:
            if (!expr_eval((const u8 *)(uptr)ru->value, c->gr, cfa, 1, &a))
                return -1;
            out->gr[r] = a;
            break;
        case RULE_UNDEF:
            if ((unsigned)r == column)
                return 0;
            break;
        default:
            break;
        }
    }
    if (f->reg[SP_REG].kind == RULE_UNSPEC || f->reg[SP_REG].kind == RULE_SAME)
        out->gr[SP_REG] = cfa;
    if (f->reg[column].kind == RULE_UNSPEC)
        return 0;
    out->gr[RA_REG] =
        out->gr
            [column]; /* (the CIE's return address column, 16 for compiler output) */
    if (!out->gr[RA_REG])
        return 0;
    return 1;
}

/* the context assembly's registers array describes */
static void context_make(Context *c, const uptr *regs)
{
    for (int i = 0; i < NREG; i++)
        c->gr[i] = regs[i];
    c->cfa = 0;
    c->lsda = 0;
    c->start = 0;
    c->exact = 0;
}

/* assembly: load the registers of c and jump to its return address */
void vcc_unwind_install(Context *c) __attribute__((noreturn));

/* ---- the two phases ---- */

static int phase_search(Exception *e, const Context *start)
{
    Context c = *start;

    for (;;) {
        FrameInfo fi;
        Context next;
        int s;

        if (!frame_state(&c, &fi))
            return URC_END_OF_STACK;
        if (fi.fde.cie.personality) {
            Personality pf = (Personality)fi.fde.cie.personality;
            int r = pf(1, UA_SEARCH_PHASE, e->exception_class, e, &c);

            if (r == URC_HANDLER_FOUND) {
                e->private_2 = c.cfa;
                return URC_NO_REASON;
            }
            if (r != URC_CONTINUE_UNWIND)
                return URC_FATAL_PHASE1_ERROR;
        }
        s = frame_step(&c, &fi, &next);
        if (s == 0)
            return URC_END_OF_STACK;
        if (s < 0)
            return URC_FATAL_PHASE1_ERROR;
        c = next;
    }
}

static int phase_cleanup(Exception *e, const Context *start)
{
    Context c = *start;

    for (;;) {
        FrameInfo fi;
        Context next;
        int actions = UA_CLEANUP_PHASE;
        int s;

        if (!frame_state(&c, &fi))
            return URC_FATAL_PHASE2_ERROR;
        if (c.cfa == e->private_2)
            actions |= UA_HANDLER_FRAME;
        if (fi.fde.cie.personality) {
            Personality pf = (Personality)fi.fde.cie.personality;
            int r = pf(1, actions, e->exception_class, e, &c);

            if (r == URC_INSTALL_CONTEXT)
                vcc_unwind_install(&c);
            if (r != URC_CONTINUE_UNWIND)
                return URC_FATAL_PHASE2_ERROR;
        }
        if (actions & UA_HANDLER_FRAME)
            return URC_FATAL_PHASE2_ERROR; /* the handler's frame installed nothing */
        s = frame_step(&c, &fi, &next);
        if (s <= 0)
            return URC_FATAL_PHASE2_ERROR;
        c = next;
    }
}

static int phase_forced(Exception *e, const Context *start)
{
    StopFunction stop = (StopFunction)e->private_1;
    void *argument = (void *)e->private_2;
    Context c = *start;

    for (;;) {
        FrameInfo fi;
        Context next;
        int have = frame_state(&c, &fi);
        int actions = UA_FORCE_UNWIND | UA_CLEANUP_PHASE;
        int s;

        if (!have)
            actions |= UA_END_OF_STACK;
        if (stop(1, actions, e->exception_class, e, &c, argument) !=
            URC_NO_REASON)
            return URC_FATAL_PHASE2_ERROR;
        if (!have)
            return URC_END_OF_STACK;
        if (fi.fde.cie.personality) {
            Personality pf = (Personality)fi.fde.cie.personality;
            int r = pf(1, actions, e->exception_class, e, &c);

            if (r == URC_INSTALL_CONTEXT)
                vcc_unwind_install(&c);
            if (r != URC_CONTINUE_UNWIND)
                return URC_FATAL_PHASE2_ERROR;
        }
        s = frame_step(&c, &fi, &next);
        if (s < 0)
            return URC_FATAL_PHASE2_ERROR;
        if (s == 0) {
            next = c;
            next.gr[RA_REG] = 0; /* the next stop call sees the end */
        }
        c = next;
    }
}

static int raise_from(Exception *e, const Context *c)
{
    int r;

    e->private_1 = 0;
    e->private_2 = 0;
    r = phase_search(e, c);
    if (r != URC_NO_REASON)
        return r;
    return phase_cleanup(e, c);
}

/* the C halves of the assembly entry points, which pass the caller's registers */

VHIDDEN int vcc_unwind_raise(Exception *e, const uptr *regs)
{
    Context c;

    context_make(&c, regs);
    return raise_from(e, &c);
}

VHIDDEN int vcc_unwind_resume(Exception *e, const uptr *regs)
{
    Context c;

    context_make(&c, regs);
    if (e->private_1)
        return phase_forced(e, &c);
    return phase_cleanup(e, &c);
}

VHIDDEN int vcc_unwind_resume_or_rethrow(Exception *e, const uptr *regs)
{
    Context c;

    context_make(&c, regs);
    if (e->private_1)
        return phase_forced(e, &c);
    return raise_from(e, &c);
}

VHIDDEN int vcc_unwind_forced(Exception *e, StopFunction stop, void *argument,
                              const uptr *regs)
{
    Context c;

    context_make(&c, regs);
    e->private_1 = (u64)(uptr)stop;
    e->private_2 = (u64)(uptr)argument;
    return phase_forced(e, &c);
}

VHIDDEN int vcc_unwind_backtrace(int (*trace)(Context *, void *),
                                 void *argument, const uptr *regs)
{
    Context c;

    context_make(&c, regs);
    for (;;) {
        FrameInfo fi;
        Context next;
        int s;

        if (!frame_state(&c, &fi))
            return URC_END_OF_STACK;
        if (trace(&c, argument) != URC_NO_REASON)
            return URC_FATAL_PHASE1_ERROR;
        s = frame_step(&c, &fi, &next);
        if (s == 0)
            return URC_END_OF_STACK;
        if (s < 0)
            return URC_FATAL_PHASE1_ERROR;
        c = next;
    }
}

/* ---- what personality routines ask of the context ---- */

uptr _Unwind_GetGR(Context *c, int index)
{
    if (index < 0 || index >= NREG)
        return 0;
    return c->gr[index];
}

void _Unwind_SetGR(Context *c, int index, uptr value)
{
    if (index >= 0 && index < NREG)
        c->gr[index] = value;
}

uptr _Unwind_GetIP(Context *c)
{
    return c->gr[RA_REG];
}

uptr _Unwind_GetIPInfo(Context *c, int *before_insn)
{
    *before_insn = c->exact;
    return c->gr[RA_REG];
}

void _Unwind_SetIP(Context *c, uptr value)
{
    c->gr[RA_REG] = value;
}

uptr _Unwind_GetCFA(Context *c)
{
    return c->cfa;
}

uptr _Unwind_GetLanguageSpecificData(Context *c)
{
    return (uptr)c->lsda;
}

uptr _Unwind_GetRegionStart(Context *c)
{
    return c->start;
}

uptr _Unwind_GetDataRelBase(Context *c)
{
    (void)c;
    return 0;
}

uptr _Unwind_GetTextRelBase(Context *c)
{
    (void)c;
    return 0;
}

void *_Unwind_FindEnclosingFunction(void *pc)
{
    Fde fde;

    if (!fde_find((uptr)pc - 1, &fde))
        return 0;
    return (void *)fde.start;
}

void _Unwind_DeleteException(Exception *e)
{
    if (e->exception_cleanup)
        e->exception_cleanup(URC_FOREIGN_EXCEPTION_CAUGHT, e);
}

/* ---- the personality routine of C frames (clang -fexceptions, GCC's cleanup attribute) ---- */

int __gcc_personality_v0(int version, int actions, u64 exception_class,
                         Exception *e, Context *c)
{
    const u8 *p, *table_end;
    uptr ip, start, landing_base;
    int before;
    u8 lp_enc, tt_enc, cs_enc;
    u64 table_length;

    (void)exception_class;
    if (version != 1)
        return URC_FATAL_PHASE1_ERROR;
    if (actions & UA_SEARCH_PHASE)
        return URC_CONTINUE_UNWIND;
    p = (const u8 *)_Unwind_GetLanguageSpecificData(c);
    if (!p)
        return URC_CONTINUE_UNWIND;
    ip = _Unwind_GetIPInfo(c, &before);
    if (!before)
        ip--;
    start = _Unwind_GetRegionStart(c);
    landing_base = start;
    lp_enc = *p++;
    if (lp_enc != 0xff && !read_encoded(lp_enc, &p, 0, start, &landing_base))
        return URC_FATAL_PHASE2_ERROR;
    tt_enc = *p++;
    if (tt_enc != 0xff)
        (void)read_uleb(&p);
    cs_enc = *p++;
    table_length = read_uleb(&p);
    table_end = p + table_length;
    while (p < table_end) {
        uptr cs_start, cs_length, cs_landing;

        if (!read_encoded(cs_enc, &p, 0, start, &cs_start) ||
            !read_encoded(cs_enc & 0x0f, &p, 0, start, &cs_length) ||
            !read_encoded(cs_enc, &p, 0, start, &cs_landing))
            return URC_FATAL_PHASE2_ERROR;
        (void)read_uleb(&p); /* the action */
        if (ip < start + cs_start)
            break;
        if (ip < start + cs_start + cs_length) {
            if (!cs_landing)
                return URC_CONTINUE_UNWIND;
            _Unwind_SetGR(c, 0, (uptr)e);
            _Unwind_SetGR(c, 1, 0);
            _Unwind_SetIP(c, landing_base + cs_landing);
            return URC_INSTALL_CONTEXT;
        }
    }
    __builtin_trap(); /* no entry covers the call: the language says terminate */
}
