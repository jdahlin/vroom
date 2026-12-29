/*
 * unwind.c: vcc's stack unwinder for x86-64 and arm64 Linux, so that a program built by
 * vcc needs neither libgcc_eh, libgcc_s nor libunwind.
 *
 * Written from the DWARF 5 standard (call frame information, 6.4; expressions,
 * 2.5) and the Itanium C++ ABI's "Exception Handling" chapter (level I, the
 * _Unwind_* interface, which libc++abi and libstdc++ call) and the pointer
 * encodings of the Linux Standard Base's .eh_frame; for arm64 also from Arm's
 * "DWARF for the Arm 64-bit Architecture" and AAPCS64.  No libgcc or LLVM source.
 *
 *   - frames come from the loaded objects' PT_GNU_EH_FRAME (dl_iterate_phdr,
 *     binary search over .eh_frame_hdr) and from __register_frame (the images
 *     vtest loads);
 *   - the call frame instructions are run for the pc, giving the rule for the
 *     CFA and for each register a call may preserve;
 *   - _Unwind_RaiseException searches (phase 1: personality routines asked
 *     whether a frame handles the exception), then unwinds (phase 2: they
 *     install cleanups and the handler); _Unwind_Resume continues phase 2,
 *     _Unwind_ForcedUnwind is phase 2 with a stop function;
 *   - a process has one unwinder: libgcc_s.so.1 when it is loaded and a frame
 *     wants it, this one otherwise ("two unwinders" below);
 *   - __gcc_personality_v0 runs a C frame's cleanups (-fexceptions).
 *
 * The entry points are assembly (unwind-x86_64.S, unwind-aarch64.S): each stores the registers
 * of its caller as they are on return into an array and calls the C function
 * here, so the unwinder never needs call frame information for itself.
 *
 * What reads tables takes any bytes: it stays inside the entry it reads and
 * fails (test/fuzz/fuzz-unwind.c, which defines UNWIND_LOAD).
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

/* the 8 bytes at an address a table gives */
#ifndef UNWIND_LOAD
#define UNWIND_LOAD(address) (*(const uptr *)(address))
#endif

/*
 * The registers a context has, by their place in it; the assembly has the same
 * ones.  register_slot: the place of the register DWARF numbers `reg`, NREG for one
 * no caller finds preserved (what a table says of it is not read).
 *   x86-64: DWARF's 0 to 15, and 16 the return address.
 *   arm64: x0 to x30, sp, the pc, and d8 to d15 (DWARF's 72 to 79), of which a call
 *   preserves the low 64 bits (AAPCS64, 6.1.2).
 */
#ifdef __aarch64__
enum { NREG = 41, SP_REG = 31, RA_REG = 32 };
static u64 register_slot(u64 reg)
{
    if (reg >= 72 && reg <= 79)
        return reg - 72 + 33;
    return reg <= RA_REG ? reg : NREG;
}
#else
enum { NREG = 17, SP_REG = 7, RA_REG = 16 };
static u64 register_slot(u64 reg)
{
    return reg < NREG ? reg : NREG;
}
#endif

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
    URC_CONTINUE_UNWIND = 8,
    URC_FOREIGN = -1 /* (this file's: libgcc_s has to do it) */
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
    u64 private_1; /* EXCEPTION_TAG, and in a forced unwind the stop function */
    u64 private_2; /* the handler's CFA; forced unwind: the stop argument */
} __attribute__((aligned(16)));

/*
 * The registers of one frame as they are when it is running its call (the
 * registers of the frame's caller after the callee's return), the frame's CFA
 * once its rules are known, and what its FDE says.  gr first: the assembly
 * reads and writes it by offset.
 */
struct _Unwind_Context {
    uptr gr[NREG];
    uptr cfa;
    const u8 *lsda;
    uptr start;
    u64 owner; /* CONTEXT_OWNER */
    s64 args_size; /* bytes of arguments pushed at the call, gone at a landing pad */
    int exact; /* gr[RA_REG] is the pc itself, not a return address: after a signal frame */
};

/* Marks of what this unwinder made, against another's.  The context's is the
   layout's version: every image of ours has an unwinder and reads the others'
   contexts, so a change of the layout changes the number.  No address has the
   exception's top bits. */
#define CONTEXT_OWNER 0x7663632d756e7731ul /* "vcc-unw1" */
#define EXCEPTION_TAG 0x7663000000000000ul
#define EXCEPTION_TAG_MASK 0xffff000000000000ul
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

/* what is left to read; a read past the end gives 0 and sets bad */
typedef struct {
    const u8 *p, *end;
    int bad;
} Reader;

static const u8 *take(Reader *r, u64 n)
{
    static const u8 zeros[8];
    const u8 *at = r->p;

    if ((u64)((uptr)r->end - (uptr)at) < n) {
        r->bad = 1;
        r->p = r->end;
        return zeros;
    }
    r->p = at + n;
    return at;
}

static u8 take8(Reader *r)
{
    return *take(r, 1);
}

static u64 take_uleb(Reader *r)
{
    u64 v = 0;
    unsigned shift = 0;
    u8 b;

    do {
        b = take8(r);
        if (shift < 64)
            v |= (u64)(b & 0x7f) << shift;
        shift += 7;
    } while (b & 0x80);
    return v;
}

static s64 take_sleb(Reader *r)
{
    u64 v = 0;
    unsigned shift = 0;
    u8 b;

    do {
        b = take8(r);
        if (shift < 64)
            v |= (u64)(b & 0x7f) << shift;
        shift += 7;
    } while (b & 0x80);
    if (shift < 64 && (b & 0x40))
        v |= ~(u64)0 << shift;
    return (s64)v;
}

/* a block of the length before it: passed over, its reader the result */
static Reader take_block(Reader *r)
{
    u64 n = take_uleb(r);
    Reader block = {r->p, r->p, 0};

    (void)take(r, n);
    if (r->bad)
        block.bad = 1;
    else
        block.end = r->p;
    return block;
}

/* reads of what has no length of its own (.eh_frame_hdr, a language table) */
static Reader reader_open(const u8 *p)
{
    Reader r = {p, (const u8 *)~(uptr)0, 0};
    return r;
}

/*
 * A pointer in the encoding of .eh_frame (DW_EH_PE_*): the low nibble the
 * format, bits 4-6 what it is relative to, bit 7 an indirection.  Returns 0
 * for a format this does not know.  DW_EH_PE_omit (0xff) reads nothing.  A
 * null pointer is 0 in the table, whatever it is relative to.
 */
static int take_encoded(u8 enc, Reader *r, uptr data_base, uptr func_base,
                        uptr *out)
{
    uptr field, v;

    *out = 0;
    if (enc == 0xff)
        return 1;
    if ((enc & 0x70) == 0x50)
        (void)take(r, -(uptr)r->p & 7); /* aligned */
    field = (uptr)r->p;
    switch (enc & 0x0f) {
    case 0x00:
    case 0x04:
    case 0x0c:
        v = read64(take(r, 8));
        break;
    case 0x01:
        v = take_uleb(r);
        break;
    case 0x02:
        v = read16(take(r, 2));
        break;
    case 0x03:
        v = read32(take(r, 4));
        break;
    case 0x09:
        v = (uptr)take_sleb(r);
        break;
    case 0x0a:
        v = (uptr)(s64)(s16)read16(take(r, 2));
        break;
    case 0x0b:
        v = (uptr)(s64)(s32)read32(take(r, 4));
        break;
    default:
        return 0;
    }
    if (r->bad)
        return 0;
    if (!v)
        return 1;
    switch (enc & 0x70) {
    case 0x00:
    case 0x50:
        break;
    case 0x10:
        v += field;
        break;
    case 0x30:
        v += data_base;
        break;
    case 0x40:
        v += func_base;
        break;
    default: /* textrel: no text base on this target */
        return 0;
    }
    if (enc & 0x80)
        v = UNWIND_LOAD(v);
    *out = v;
    return 1;
}

/* ---- CIE and FDE ---- */

typedef struct {
    Reader insn;
    u64 code_align;
    s64 data_align;
    u8 fde_enc;  /* 'R' */
    u8 lsda_enc; /* 'L', 0xff when the CIE has none */
    u8 signal;   /* 'S' */
    u8 b_key;    /* 'B': return addresses are signed with key B (arm64) */
    u8 has_z;
    const u8 *entry;    /* where it is */
    unsigned ra_column; /* the register that holds the return address */
    uptr personality;   /* 'P' */
} Cie;

typedef struct {
    Cie cie;
    Reader insn;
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

/* what is in an entry behind its length; bad at the terminator */
static Reader entry_reader(const u8 *e)
{
    Reader r = {e + 4, entry_end(e), 0};

    if (read32(e) == 0xffffffffu)
        r.p = e + 12;
    if (!r.end || r.end < r.p) {
        r.end = r.p;
        r.bad = 1;
    }
    return r;
}

/* e is a CIE's length field */
static int cie_parse(const u8 *e, Cie *c)
{
    Reader r = entry_reader(e);
    const u8 *letters;
    u8 version;

    if (read32(take(&r, 4)) != 0) /* the id */
        return 0;
    version = take8(&r);
    if (version != 1 && version != 3)
        return 0;
    letters = r.p;
    while (take8(&r))
        ;
    if (r.bad)
        return 0;
    c->entry = e;
    c->has_z = letters[0] == 'z';
    if (letters[0] && !c->has_z)
        return 0; /* (its data has no length: what follows cannot be found) */
    c->fde_enc = 0;
    c->lsda_enc = 0xff;
    c->signal = 0;
    c->b_key = 0;
    c->personality = 0;
    c->code_align = take_uleb(&r);
    c->data_align = take_sleb(&r);
    if (version == 1)
        c->ra_column = take8(&r);
    else
        c->ra_column = (unsigned)take_uleb(&r);
    if (c->has_z) {
        Reader data = take_block(&r);

        for (const u8 *a = letters + 1; *a; a++) {
            if (*a == 'R') {
                c->fde_enc = take8(&data);
            } else if (*a == 'L') {
                c->lsda_enc = take8(&data);
            } else if (*a == 'P') {
                u8 enc = take8(&data);

                if (!take_encoded(enc, &data, 0, 0, &c->personality))
                    return 0;
            } else if (*a == 'S') {
                c->signal = 1;
            } else if (*a == 'B') {
                c->b_key = 1;
            } else if (*a == 'G') {
                /* (its stack is tagged memory, which the frame's own code untags) */
            } else {
                break; /* the rest is skipped through the length */
            }
        }
        if (data.bad)
            return 0;
    }
    c->insn = r;
    return !r.bad;
}

/* e is an FDE's length field; fails for a CIE.  out->cie may be the one of the frame before. */
static int fde_parse(const u8 *e, Fde *f)
{
    Reader r = entry_reader(e);
    const u8 *id_at = r.p;
    u32 id = read32(take(&r, 4));
    uptr v;

    if (r.bad || id == 0)
        return 0;
    if (f->cie.entry != id_at - id) {
        f->cie.entry = 0;
        if (!cie_parse(id_at - id, &f->cie)) {
            f->cie.entry = 0;
            return 0;
        }
    }
    if (!take_encoded(f->cie.fde_enc, &r, 0, 0, &f->start))
        return 0;
    if (!take_encoded(f->cie.fde_enc & 0x0f, &r, 0, 0, &f->range))
        return 0;
    f->lsda = 0;
    if (f->cie.has_z) {
        Reader data = take_block(&r);

        if (f->cie.lsda_enc != 0xff) {
            if (!take_encoded(f->cie.lsda_enc, &data, 0, f->start, &v))
                return 0;
            f->lsda = (const u8 *)v;
        }
    }
    f->insn = r;
    return !r.bad;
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
    Reader r = reader_open(hdr + 4);
    uptr eh_frame, count;
    u8 count_enc, table_enc;

    if (hdr[0] != 1)
        return 0;
    count_enc = hdr[2];
    table_enc = hdr[3];
    if (!take_encoded(hdr[1], &r, (uptr)hdr, 0, &eh_frame))
        return 0;
    if (count_enc == 0xff || table_enc != 0x3b)
        return walk_eh_frame((const u8 *)eh_frame, pc, out);
    if (!take_encoded(count_enc, &r, (uptr)hdr, 0, &count))
        return 0;
    const u8 *p = r.p;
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

/* ---- two unwinders ----
 *
 * An _Unwind_Context is private to the unwinder that made it, and a
 * personality routine reads it with the _Unwind_Get* its own image is linked
 * with.  libstdc++.so, libc++abi.so and glibc (pthread_cancel, pthread_exit,
 * backtrace) take libgcc_s.so.1's; an image of ours has these, hidden.  Both
 * may be in one process, so
 *   - what starts here is handed to libgcc_s, when it is loaded, before a
 *     personality or callback of another image is called: the search phase has
 *     changed nothing, so it can start again there;
 *   - _Unwind_Resume continues where the exception came from (its tag);
 *   - _Unwind_Get* and _Unwind_Set* pass a context that is not ours on.
 * Another image of ours reads our contexts itself.
 */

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
    u64 adds, subs; /* how many objects were loaded and unloaded */
};
int dl_iterate_phdr(int (*callback)(struct dl_phdr_info *, unsigned long,
                                    void *),
                    void *data);
/* (weak: a static program is without, musl without the last) */
extern void *dlopen(const char *file, int mode) __attribute__((weak));
extern void *dlsym(void *handle, const char *name) __attribute__((weak));
struct
    dl_find_object { /* the GNU C Library manual, "Dynamic Linker Introspection" */
    u64 flags;
    uptr map_start, map_end;
    void *link_map;
    const u8 *eh_frame; /* PT_GNU_EH_FRAME */
    u64 reserved[11];
};
extern int _dl_find_object(void *address, struct dl_find_object *result)
    __attribute__((weak));

enum {
    FOREIGN_RAISE,
    FOREIGN_RESUME,
    FOREIGN_RETHROW,
    FOREIGN_FORCED,
    FOREIGN_BACKTRACE,
    FOREIGN_GET_GR,
    FOREIGN_SET_GR,
    FOREIGN_GET_IP,
    FOREIGN_GET_IP_INFO,
    FOREIGN_SET_IP,
    FOREIGN_GET_CFA,
    FOREIGN_GET_LSDA,
    FOREIGN_GET_START,
    FOREIGN_GET_DATA_BASE,
    FOREIGN_GET_TEXT_BASE,
    FOREIGN_REGISTER,
    FOREIGN_DEREGISTER,
    FOREIGN_COUNT
};
static const char *const foreign_names[FOREIGN_COUNT] = {
    [FOREIGN_RAISE] = "_Unwind_RaiseException",
    [FOREIGN_RESUME] = "_Unwind_Resume",
    [FOREIGN_RETHROW] = "_Unwind_Resume_or_Rethrow",
    [FOREIGN_FORCED] = "_Unwind_ForcedUnwind",
    [FOREIGN_BACKTRACE] = "_Unwind_Backtrace",
    [FOREIGN_GET_GR] = "_Unwind_GetGR",
    [FOREIGN_SET_GR] = "_Unwind_SetGR",
    [FOREIGN_GET_IP] = "_Unwind_GetIP",
    [FOREIGN_GET_IP_INFO] = "_Unwind_GetIPInfo",
    [FOREIGN_SET_IP] = "_Unwind_SetIP",
    [FOREIGN_GET_CFA] = "_Unwind_GetCFA",
    [FOREIGN_GET_LSDA] = "_Unwind_GetLanguageSpecificData",
    [FOREIGN_GET_START] = "_Unwind_GetRegionStart",
    [FOREIGN_GET_DATA_BASE] = "_Unwind_GetDataRelBase",
    [FOREIGN_GET_TEXT_BASE] = "_Unwind_GetTextRelBase",
    [FOREIGN_REGISTER] = "__register_frame",
    [FOREIGN_DEREGISTER] = "__deregister_frame",
};
static uptr foreign[FOREIGN_COUNT];
static int foreign_ready;
static u64 foreign_missed_at; /* the loader's adds + 1 when it was not there */

static int adds_callback(struct dl_phdr_info *info, unsigned long size,
                         void *data)
{
    if (size >= sizeof *info)
        *(u64 *)data = info->adds + 1;
    return 1;
}

/* libgcc_s's functions, or null when it is not loaded (this never loads it) */
static const uptr *foreign_find(void)
{
    uptr found[FOREIGN_COUNT];
    u64 adds = 0;
    void *library;

    if (__atomic_load_n(&foreign_ready, __ATOMIC_ACQUIRE))
        return foreign;
    if (!dlopen || !dlsym)
        return 0;
    dl_iterate_phdr(adds_callback, &adds);
    if (adds && adds == __atomic_load_n(&foreign_missed_at, __ATOMIC_RELAXED))
        return 0;
    /* (RTLD_LAZY | RTLD_NOLOAD; it stays loaded from here on) */
    library = dlopen("libgcc_s.so.1", 1 | 4);
    if (library) {
        for (int i = 0; i < FOREIGN_COUNT; i++) {
            found[i] = (uptr)dlsym(library, foreign_names[i]);
            if (!found[i])
                library = 0;
        }
    }
    if (!library) {
        __atomic_store_n(&foreign_missed_at, adds, __ATOMIC_RELAXED);
        return 0;
    }
    /* (the loader's lock is not taken with ours held) */
    lock_take();
    if (!foreign_ready) {
        for (int i = 0; i < FOREIGN_COUNT; i++)
            foreign[i] = found[i];
        for (int i = 0; i < registered_count; i++)
            ((void (*)(const u8 *))found[FOREIGN_REGISTER])(registered[i]);
        __atomic_store_n(&foreign_ready, 1, __ATOMIC_RELEASE);
    }
    lock_drop();
    return foreign;
}

/* the function for a context or an exception that is not ours */
static uptr foreign_function(int which)
{
    const uptr *functions = foreign_find();

    if (!functions)
        __builtin_trap(); /* (an unwinder this does not know: LLVM's, or a static libgcc_eh) */
    return functions[which];
}

VHIDDEN void vcc_unwind_register(const u8 *begin)
{
    if (!begin || read32(begin) == 0)
        return;
    (void)foreign_find(); /* (glibc's backtrace asks libgcc_s alone) */
    lock_take();
    if (registered_count == REGISTERED_MAX)
        __builtin_trap(); /* (a frame no lookup can find would unwind wrongly: stop here) */
    registered[registered_count] = begin;
    __atomic_store_n(&registered_count, registered_count + 1, __ATOMIC_RELEASE);
    if (foreign_ready)
        ((void (*)(const u8 *))foreign[FOREIGN_REGISTER])(begin);
    lock_drop();
}

VHIDDEN void vcc_unwind_deregister(const u8 *begin)
{
    lock_take();
    for (int i = 0; i < registered_count; i++) {
        if (registered[i] == begin) {
            registered[i] = registered[registered_count - 1];
            __atomic_store_n(&registered_count, registered_count - 1,
                             __ATOMIC_RELEASE);
            if (foreign_ready)
                ((void (*)(const u8 *))foreign[FOREIGN_DEREGISTER])(begin);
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

/* the loaded object an address is in: where it starts, its .eh_frame_hdr */
struct loaded {
    uptr address;
    uptr base;
    const u8 *hdr;
};

static int loaded_callback(struct dl_phdr_info *info, unsigned long size,
                           void *data)
{
    struct loaded *l = data;
    const u8 *hdr = 0;
    int inside = 0;

    (void)size;
    for (unsigned i = 0; i < info->phnum; i++) {
        const struct phdr64 *ph = &info->phdr[i];

        if (ph->type == 1 /* PT_LOAD */ &&
            l->address - (info->addr + ph->vaddr) < ph->memsz)
            inside = 1;
        else if (ph->type == 0x6474e550 /* PT_GNU_EH_FRAME */)
            hdr = (const u8 *)(info->addr + ph->vaddr);
    }
    if (!inside)
        return 0;
    l->base = (uptr)info->phdr; /* (one for each object, and not 0) */
    l->hdr = hdr;
    return 1;
}

static struct loaded loaded_find(uptr address)
{
    struct loaded l = {address, 0, 0};

    /* (glibc 2.35's takes no lock, so threads throw side by side) */
    if (_dl_find_object) {
        struct dl_find_object found;

        if (!_dl_find_object((void *)address, &found)) {
            l.base = found.map_start;
            l.hdr = found.eh_frame;
        }
        return l;
    }
    dl_iterate_phdr(loaded_callback, &l);
    return l;
}

static int fde_find(uptr pc, Fde *out)
{
    if (__atomic_load_n(&registered_count, __ATOMIC_ACQUIRE)) {
        lock_take();
        for (int i = 0; i < registered_count; i++) {
            if (walk_eh_frame(registered[i], pc, out)) {
                lock_drop();
                return 1;
            }
        }
        lock_drop();
    }
    struct loaded l = loaded_find(pc);

    return l.hdr && hdr_find(l.hdr, pc, out);
}

/* function (a personality, a callback) is of an image that has an unwinder of
   its own, and that is libgcc_s */
static int foreign_wanted(uptr function)
{
    static uptr own; /* the last found in this image */

    if (function == __atomic_load_n(&own, __ATOMIC_RELAXED))
        return 0;
    if (loaded_find(function).base == loaded_find((uptr)&foreign_wanted).base) {
        __atomic_store_n(&own, function, __ATOMIC_RELAXED);
        return 0;
    }
    return foreign_find() != 0;
}

/* ---- DWARF expressions (2.5; those of call frame information, 6.4.2: no object, no call) ---- */

static int expr_eval(Reader r, const uptr *gr, uptr initial, int has_initial,
                     uptr *result)
{
    const u8 *begin = r.p;
    u64 st[16];
    int sp = 0;
    int steps = 0;
#define PUSH(v)                                                                \
    do {                                                                       \
        if (sp >= 16)                                                          \
            return 0;                                                          \
        st[sp++] = (v);                                                        \
    } while (0)

    if (has_initial)
        st[sp++] = initial;
    while (r.p < r.end) {
        u8 op = take8(&r);
        u64 a, b;

        if (++steps > 10000)
            return 0;                   /* (a loop that does not end) */
        if (op >= 0x30 && op <= 0x4f) { /* lit0-lit31 */
            PUSH(op - 0x30u);
            continue;
        }
        if ((op >= 0x70 && op <= 0x8f) ||
            op == 0x92) { /* breg0-breg31, bregx */
            u64 reg = op - 0x70u;

            if (op == 0x92)
                reg = take_uleb(&r);
            reg = register_slot(reg);
            if (reg >= NREG)
                return 0;
            PUSH(gr[reg] + (uptr)take_sleb(&r));
            continue;
        }
        switch (op) { /* those that only push */
        case 0x03:    /* addr */
        case 0x0e:
        case 0x0f:
            PUSH(read64(take(&r, 8)));
            continue;
        case 0x08:
            PUSH(take8(&r));
            continue;
        case 0x09:
            PUSH((u64)(s64)(s8)take8(&r));
            continue;
        case 0x0a:
            PUSH(read16(take(&r, 2)));
            continue;
        case 0x0b:
            PUSH((u64)(s64)(s16)read16(take(&r, 2)));
            continue;
        case 0x0c:
            PUSH(read32(take(&r, 4)));
            continue;
        case 0x0d:
            PUSH((u64)(s64)(s32)read32(take(&r, 4)));
            continue;
        case 0x10:
            PUSH(take_uleb(&r));
            continue;
        case 0x11:
            PUSH((u64)take_sleb(&r));
            continue;
        case 0x2f:   /* skip */
        case 0x28: { /* bra */
            s64 by = (s16)read16(take(&r, 2));

            if (op == 0x28) {
                if (sp < 1)
                    return 0;
                if (!st[--sp])
                    continue;
            }
            if (by < begin - r.p || by > r.end - r.p)
                return 0;
            r.p += by;
            continue;
        }
        case 0x96: /* nop */
            continue;
        default:
            break;
        }
        if (sp < 1)
            return 0;
        a = st[sp - 1];
        switch (op) { /* those on the top */
        case 0x06:    /* deref */
            st[sp - 1] = UNWIND_LOAD(a);
            continue;
        case 0x94: { /* deref_size */
            u8 size = take8(&r);

            if (size < 1 || size > 8)
                return 0;
            st[sp - 1] = 0;
            for (u8 i = 0; i < size; i++) {
                uptr at = a + i;

                st[sp - 1] |=
                    (u64)(UNWIND_LOAD(at & ~(uptr)7) >> (at & 7) * 8 & 0xff)
                    << i * 8;
            }
            continue;
        }
        case 0x12: /* dup */
            PUSH(a);
            continue;
        case 0x13: /* drop */
            sp--;
            continue;
        case 0x15: { /* pick */
            u8 index = take8(&r);

            if (index >= sp)
                return 0;
            a = st[sp - 1 - index];
            PUSH(a);
            continue;
        }
        case 0x19: /* abs */
            if ((s64)a < 0)
                st[sp - 1] = -a;
            continue;
        case 0x1f: /* neg */
            st[sp - 1] = -a;
            continue;
        case 0x20: /* not */
            st[sp - 1] = ~a;
            continue;
        case 0x23: /* plus_uconst */
            st[sp - 1] += take_uleb(&r);
            continue;
        default:
            break;
        }
        if (sp < 2)
            return 0;
        b = a;
        a = st[sp - 2];
        switch (op) { /* those on two: a, then b on the top */
        case 0x14:    /* over */
            PUSH(a);
            continue;
        case 0x16: /* swap */
            st[sp - 1] = a;
            st[sp - 2] = b;
            continue;
        case 0x17: /* rot */
            if (sp < 3)
                return 0;
            st[sp - 1] = a;
            st[sp - 2] = st[sp - 3];
            st[sp - 3] = b;
            continue;
        case 0x1a:
            a &= b;
            break;
        case 0x1b: /* div, signed */
            if (!b || (b == ~(u64)0 && a == 1ul << 63))
                return 0;
            a = (u64)((s64)a / (s64)b);
            break;
        case 0x1c:
            a -= b;
            break;
        case 0x1d: /* mod */
            if (!b)
                return 0;
            a %= b;
            break;
        case 0x1e:
            a *= b;
            break;
        case 0x21:
            a |= b;
            break;
        case 0x22:
            a += b;
            break;
        case 0x24: /* shl */
            a = b < 64 ? a << b : 0;
            break;
        case 0x25: /* shr */
            a = b < 64 ? a >> b : 0;
            break;
        case 0x26: /* shra */
            a = (u64)((s64)a >> (b < 64 ? b : 63));
            break;
        case 0x27:
            a ^= b;
            break;
        case 0x29: /* eq; the order of these is of signed values */
            a = a == b;
            break;
        case 0x2a:
            a = (s64)a >= (s64)b;
            break;
        case 0x2b:
            a = (s64)a > (s64)b;
            break;
        case 0x2c:
            a = (s64)a <= (s64)b;
            break;
        case 0x2d:
            a = (s64)a < (s64)b;
            break;
        case 0x2e:
            a = a != b;
            break;
        default:
            return 0;
        }
        sp--;
        st[sp - 1] = a;
    }
    if (sp < 1 || r.bad)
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
    RULE_EXPR, /* saved at the address an expression gives (value: where it is) */
    RULE_VAL_EXPR
};

/* one row of the table: a rule for each register, and the CFA's */
typedef struct {
    s64 value[NREG];
    u8 kind[NREG];
    u8 cfa_expr_given;
    u8 return_signed; /* arm64: the return address is, with the CFA */
    unsigned cfa_reg;
    s64 cfa_offset;
    Reader cfa_expr;
} Frame;

static void rule_set(Frame *f, u64 reg, int kind, s64 value)
{
    reg = register_slot(reg);
    if (reg < NREG) {
        f->kind[reg] = (u8)kind;
        f->value[reg] = value;
    }
}

/* DW_CFA_restore: what the CIE says, null while its own instructions run */
static void rule_restore(Frame *f, u64 reg, const Frame *initial)
{
    reg = register_slot(reg);
    if (reg >= NREG)
        return;
    f->kind[reg] = initial ? initial->kind[reg] : RULE_UNSPEC;
    f->value[reg] = initial ? initial->value[reg] : 0;
}

/*
 * Run the instructions of r until the location passes pc.  initial is
 * the CIE's table (what DW_CFA_restore goes back to), null while running the
 * CIE's own instructions.  args_size: DW_CFA_GNU_args_size, no part of a row.
 * An instruction this does not know fails: a wrong row unwinds into nowhere.
 */
static int cfi_run(Reader r, const Cie *cie, uptr pc, uptr loc, Frame *f,
                   const Frame *initial, s64 *args_size)
{
    Frame saved[32];
    int depth = 0;
    s64 da = cie->data_align;
    u64 ca = cie->code_align;

    while (r.p < r.end) {
        u8 op = take8(&r);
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
            off = (s64)(take_uleb(&r) * (u64)da);
            rule_set(f, lo, RULE_OFFSET, off);
            continue;
        }
        if (hi == 0xc0) {
            rule_restore(f, lo, initial);
            continue;
        }
        switch (op) {
        case 0x00: /* nop */
            break;
        case 0x01: /* set_loc */
            if (!take_encoded(cie->fde_enc, &r, 0, 0, &next))
                return 0;
            if (next > pc)
                return 1;
            loc = next;
            break;
        case 0x02:
            next = loc + take8(&r) * ca;
            if (next > pc)
                return 1;
            loc = next;
            break;
        case 0x03:
            next = loc + read16(take(&r, 2)) * ca;
            if (next > pc)
                return 1;
            loc = next;
            break;
        case 0x04:
            next = loc + read32(take(&r, 4)) * ca;
            if (next > pc)
                return 1;
            loc = next;
            break;
        case 0x05: /* offset_extended */
            reg = take_uleb(&r);
            off = (s64)(take_uleb(&r) * (u64)da);
            rule_set(f, reg, RULE_OFFSET, off);
            break;
        case 0x06: /* restore_extended */
            rule_restore(f, take_uleb(&r), initial);
            break;
        case 0x07: /* undefined */
            rule_set(f, take_uleb(&r), RULE_UNDEF, 0);
            break;
        case 0x08: /* same_value */
            rule_set(f, take_uleb(&r), RULE_SAME, 0);
            break;
        case 0x09: /* register */
            reg = take_uleb(&r);
            reg2 = take_uleb(&r);
            rule_set(f, reg, RULE_REG, (s64)register_slot(reg2));
            break;
        case 0x0a: /* remember_state */
            if (depth == 32)
                return 0; /* (more nested saves than a table of rows: not a wrong row) */
            saved[depth++] = *f;
            break;
        case 0x0b: /* restore_state */
            if (depth == 0)
                return 0;
            *f = saved[--depth];
            break;
        case 0x0c: /* def_cfa */
            f->cfa_reg = (unsigned)register_slot(take_uleb(&r));
            f->cfa_offset = (s64)take_uleb(&r);
            f->cfa_expr_given = 0;
            break;
        case 0x0d: /* def_cfa_register */
            f->cfa_reg = (unsigned)register_slot(take_uleb(&r));
            f->cfa_expr_given = 0;
            break;
        case 0x0e: /* def_cfa_offset */
            f->cfa_offset = (s64)take_uleb(&r);
            break;
        case 0x0f: /* def_cfa_expression */
            f->cfa_expr = take_block(&r);
            f->cfa_expr_given = 1;
            break;
        case 0x10: /* expression */
        case 0x16: /* val_expression */
            reg = take_uleb(&r);
            rule_set(f, reg, op == 0x10 ? RULE_EXPR : RULE_VAL_EXPR,
                     (s64)(uptr)r.p);
            (void)take_block(&r);
            break;
        case 0x11: /* offset_extended_sf */
            reg = take_uleb(&r);
            off = (s64)((u64)take_sleb(&r) * (u64)da);
            rule_set(f, reg, RULE_OFFSET, off);
            break;
        case 0x12: /* def_cfa_sf */
            f->cfa_reg = (unsigned)register_slot(take_uleb(&r));
            f->cfa_offset = (s64)((u64)take_sleb(&r) * (u64)da);
            f->cfa_expr_given = 0;
            break;
        case 0x13: /* def_cfa_offset_sf */
            f->cfa_offset = (s64)((u64)take_sleb(&r) * (u64)da);
            break;
        case 0x14: /* val_offset */
            reg = take_uleb(&r);
            off = (s64)(take_uleb(&r) * (u64)da);
            rule_set(f, reg, RULE_VAL_OFFSET, off);
            break;
        case 0x15: /* val_offset_sf */
            reg = take_uleb(&r);
            off = (s64)((u64)take_sleb(&r) * (u64)da);
            rule_set(f, reg, RULE_VAL_OFFSET, off);
            break;
#ifdef __aarch64__
        case 0x2d: /* AARCH64_negate_ra_state */
            f->return_signed ^= 1;
            break;
#endif
        case 0x2e: /* GNU_args_size */
            *args_size = (s64)take_uleb(&r);
            break;
        case 0x2f: /* GNU_negative_offset_extended */
            reg = take_uleb(&r);
            off = (s64)(-take_uleb(&r) * (u64)da);
            rule_set(f, reg, RULE_OFFSET, off);
            break;
        default:
            return 0;
        }
    }
    return !r.bad;
}

/* ---- frames ---- */

typedef struct {
    Fde fde;
    Frame frame;
    Frame initial;        /* the CIE's row, */
    const u8 *initial_of; /* and which CIE's: callers often share one */
    const u8
        *signal_frame; /* the kernel's, which no table describes, or null */
} FrameInfo;

/* ---- what differs between the processors in a frame ---- */

#ifdef __aarch64__
/*
 * A signal handler returns into two instructions, `mov x8, #139` and `svc #0`
 * (rt_sigreturn), of the kernel's vDSO, which gives no table for them, or of the C
 * library.  At its stack pointer is what the kernel saved (Linux's <asm/ucontext.h>
 * and <asm/sigcontext.h>): siginfo_t's 128 bytes, and in the ucontext_t after it, at
 * 176, the fault's address, x0 to x30, sp and pc, and at 288 records of {magic, size,
 * data}: FPSIMD's is {fpsr, fpcr, v0 to v31}.  Null when c is not at such a frame.
 */
static const u8 *signal_frame_find(const Context *c)
{
    const u32 *code = (const u32 *)c->gr[RA_REG];

    if ((uptr)code & 3 || code[0] != 0xd2801168u || code[1] != 0xd4000001u)
        return 0;
    return (const u8 *)c->gr[SP_REG] + 128 + 176;
}

static void signal_frame_step(Context *c, const u8 *saved)
{
    enum { FPSIMD_MAGIC = 0x46508001 };

    for (unsigned r = 0; r <= RA_REG; r++)
        c->gr[r] = read64(saved + 8 + r * 8);
    for (const u8 *record = saved + 288; read32(record);
         record += read32(record + 4)) {
        if (read32(record) == FPSIMD_MAGIC) {
            for (unsigned r = 0; r < 8; r++)
                c->gr[33 + r] = read64(record + 16 + (8 + r) * 16);
            break;
        }
        if (read32(record + 4) < 8)
            break;
    }
}

/* a return address without its signature (Armv8.3-A pointer authentication), which was made with
   the stack pointer at the function's entry, the CFA.  The instructions are hints: a processor
   without them has not signed either.  A wrong signature gives an address that faults. */
static uptr return_address_plain(uptr address, uptr cfa, const FrameInfo *fi)
{
    register uptr x17 __asm__("x17") = address;
    register uptr x16 __asm__("x16") = cfa;

    if (!fi->frame.return_signed)
        return address;
    if (fi->fde.cie.b_key)
        __asm__("hint #14" : "+r"(x17) : "r"(x16)); /* autib1716 */
    else
        __asm__("hint #12" : "+r"(x17) : "r"(x16)); /* autia1716 */
    return x17;
}

/* a function that has not stored its return address has it in x30 still */
enum { RETURN_ADDRESS_IN_REGISTER = 1 };
#else
/* (x86-64's are described: the C library's function has a table, marked 'S') */
static const u8 *signal_frame_find(const Context *c)
{
    (void)c;
    return 0;
}

static void signal_frame_step(Context *c, const u8 *saved)
{
    (void)c;
    (void)saved;
}

static uptr return_address_plain(uptr address, uptr cfa, const FrameInfo *fi)
{
    (void)cfa;
    (void)fi;
    return address;
}

enum { RETURN_ADDRESS_IN_REGISTER = 0 };
#endif

static void frame_info_start(FrameInfo *fi)
{
    fi->fde.cie.entry = 0;
    fi->initial_of = 0;
    fi->signal_frame = 0;
}

/* the rules for pc of the FDE found: runs its instructions and sets c's CFA,
   language data and region start */
static int frame_rules(Context *c, FrameInfo *fi, uptr pc)
{
    s64 args_size = 0;

    if (fi->initial_of != fi->fde.cie.entry) {
        fi->initial_of = 0;
        for (int i = 0; i < NREG; i++) {
            fi->initial.kind[i] = RULE_UNSPEC;
            fi->initial.value[i] = 0;
        }
        fi->initial.cfa_expr_given = 0;
        fi->initial.return_signed = 0;
        fi->initial.cfa_reg = NREG; /* (until an instruction says) */
        fi->initial.cfa_offset = 0;
        if (!cfi_run(fi->fde.cie.insn, &fi->fde.cie, ~(uptr)0, fi->fde.start,
                     &fi->initial, 0, &args_size))
            return 0;
        fi->initial_of = fi->fde.cie.entry;
    }
    fi->frame = fi->initial;
    if (!cfi_run(fi->fde.insn, &fi->fde.cie, pc, fi->fde.start, &fi->frame,
                 &fi->initial, &args_size))
        return 0;
    c->args_size = args_size;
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
 * The rules of the frame c is in, whose FDE is found by the pc, or by the
 * return address minus one, which is inside the call.  0 at a pc no table
 * covers.
 */
static int frame_state(Context *c, FrameInfo *fi)
{
    uptr pc = c->gr[RA_REG];

    c->cfa = 0;
    c->lsda = 0;
    c->start = 0;
    if (!pc)
        return 0;
    if (!c->exact)
        pc--;
    fi->signal_frame = 0;
    const int found = fde_find(pc, &fi->fde);

    /* (Linux before 5.8 has a table there, which leads to the interrupted function's caller) */
    if (!c->exact && (!found || fi->fde.cie.signal))
        fi->signal_frame = signal_frame_find(c);
    if (!fi->signal_frame)
        return found && frame_rules(c, fi, pc);
    fi->fde.cie.entry = 0; /* (what a search leaves half read) */
    fi->fde.cie.personality = 0;
    c->cfa = c->gr[SP_REG];
    return 1;
}

/* the expression of a rule, whose length is before it (cfi_run has read past it) */
static Reader rule_block(s64 value)
{
    Reader at = reader_open((const u8 *)(uptr)value);
    return take_block(&at);
}

/*
 * Makes c the context of the frame's caller.  1 on success, 0 at the outermost frame
 * (the return address undefined or null), -1 when a rule cannot be applied.
 */
static int frame_step(Context *c, const FrameInfo *fi)
{
    const Frame *f = &fi->frame;
    uptr cfa = c->cfa;
    uptr old[NREG];
    unsigned column = fi->fde.cie.ra_column;

    if (fi->signal_frame) {
        signal_frame_step(c, fi->signal_frame);
        c->cfa = 0;
        c->exact = 1;
        return c->gr[RA_REG] != 0;
    }
    column = (unsigned)register_slot(column);
    if (column >= NREG)
        return -1;
    for (int r = 0; r < NREG; r++)
        old[r] = c->gr[r];
    c->cfa = 0;
    c->lsda = 0;
    c->start = 0;
    c->exact = fi->fde.cie.signal;
    for (int r = 0; r < NREG; r++) {
        s64 value = f->value[r];
        uptr a;

        switch (f->kind[r]) {
        case RULE_OFFSET:
            c->gr[r] = UNWIND_LOAD(cfa + (uptr)value);
            break;
        case RULE_VAL_OFFSET:
            c->gr[r] = cfa + (uptr)value;
            break;
        case RULE_REG:
            if ((u64)value >= NREG)
                return -1;
            c->gr[r] = old[value];
            break;
        case RULE_EXPR:
            if (!expr_eval(rule_block(value), old, cfa, 1, &a))
                return -1;
            c->gr[r] = UNWIND_LOAD(a);
            break;
        case RULE_VAL_EXPR:
            if (!expr_eval(rule_block(value), old, cfa, 1, &a))
                return -1;
            c->gr[r] = a;
            break;
        case RULE_UNDEF:
            if ((unsigned)r == column)
                return 0;
            break;
        default:
            break;
        }
    }
    if (f->kind[SP_REG] == RULE_UNSPEC || f->kind[SP_REG] == RULE_SAME)
        c->gr[SP_REG] = cfa;
    if (f->kind[column] == RULE_UNSPEC && !RETURN_ADDRESS_IN_REGISTER)
        return 0;
    /* (the CIE's return address column: for compiler output 16 on x86-64, 30 on arm64) */
    c->gr[column] = return_address_plain(c->gr[column], cfa, fi);
    c->gr[RA_REG] = c->gr[column];
    if (!c->gr[RA_REG])
        return 0;
    if (c->gr[RA_REG] == old[RA_REG] && c->gr[SP_REG] == old[SP_REG])
        return -1; /* (tables that lead nowhere) */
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
    c->args_size = 0;
    c->exact = 0;
    c->owner = CONTEXT_OWNER;
}

/* assembly: load the registers of c and jump to its return address */
VHIDDEN void vcc_unwind_install(Context *c) __attribute__((noreturn));

/* to the landing pad a personality has set: the arguments pushed for the call
   are gone there, as after its return (GCC's code without a frame pointer) */
static void __attribute__((noreturn)) context_install(Context *c)
{
    c->gr[SP_REG] += (uptr)c->args_size;
    vcc_unwind_install(c);
}

/* ---- the two phases ----
 *
 * What an entry point returns is a reason code, or the address of libgcc_s's
 * function of the same name, which the assembly then jumps to with the
 * caller's arguments.
 */

static int exception_ours(const Exception *e)
{
    return (e->private_1 & EXCEPTION_TAG_MASK) == EXCEPTION_TAG;
}

/* the stop function of an exception of ours in a forced unwind, or null */
static StopFunction exception_stop(const Exception *e)
{
    return (StopFunction)(e->private_1 & ~EXCEPTION_TAG_MASK);
}

/* finds the handler: *cfa is its frame's */
static int phase_search(Exception *e, const Context *start, uptr *cfa)
{
    Context c = *start;
    FrameInfo fi;

    frame_info_start(&fi);
    for (;;) {
        int s;

        if (!frame_state(&c, &fi))
            return URC_END_OF_STACK;
        if (fi.fde.cie.personality) {
            Personality pf = (Personality)fi.fde.cie.personality;
            int r;

            if (foreign_wanted(fi.fde.cie.personality))
                return URC_FOREIGN;
            r = pf(1, UA_SEARCH_PHASE, e->exception_class, e, &c);
            if (r == URC_HANDLER_FOUND) {
                *cfa = c.cfa;
                return URC_NO_REASON;
            }
            if (r != URC_CONTINUE_UNWIND)
                return URC_FATAL_PHASE1_ERROR;
        }
        s = frame_step(&c, &fi);
        if (s == 0)
            return URC_END_OF_STACK;
        if (s < 0)
            return URC_FATAL_PHASE1_ERROR;
    }
}

static int phase_cleanup(Exception *e, Context *c)
{
    FrameInfo fi;

    frame_info_start(&fi);
    for (;;) {
        int actions = UA_CLEANUP_PHASE;

        if (!frame_state(c, &fi))
            return URC_FATAL_PHASE2_ERROR;
        if (c->cfa == e->private_2)
            actions |= UA_HANDLER_FRAME;
        if (fi.fde.cie.personality) {
            Personality pf = (Personality)fi.fde.cie.personality;
            int r = pf(1, actions, e->exception_class, e, c);

            if (r == URC_INSTALL_CONTEXT)
                context_install(c);
            if (r != URC_CONTINUE_UNWIND)
                return URC_FATAL_PHASE2_ERROR;
        }
        if (actions & UA_HANDLER_FRAME)
            return URC_FATAL_PHASE2_ERROR; /* the handler's frame installed nothing */
        if (frame_step(c, &fi) <= 0)
            return URC_FATAL_PHASE2_ERROR;
    }
}

static int phase_forced(Exception *e, Context *c)
{
    StopFunction stop = exception_stop(e);
    void *argument = (void *)e->private_2;
    FrameInfo fi;

    frame_info_start(&fi);
    for (;;) {
        int have = frame_state(c, &fi);
        int actions = UA_FORCE_UNWIND | UA_CLEANUP_PHASE;
        int s;

        if (!have)
            actions |= UA_END_OF_STACK;
        if (stop(1, actions, e->exception_class, e, c, argument) !=
            URC_NO_REASON)
            return URC_FATAL_PHASE2_ERROR;
        if (!have)
            return URC_END_OF_STACK;
        if (fi.fde.cie.personality) {
            Personality pf = (Personality)fi.fde.cie.personality;
            int r = pf(1, actions, e->exception_class, e, c);

            if (r == URC_INSTALL_CONTEXT)
                context_install(c);
            if (r != URC_CONTINUE_UNWIND)
                return URC_FATAL_PHASE2_ERROR;
        }
        s = frame_step(c, &fi);
        if (s < 0)
            return URC_FATAL_PHASE2_ERROR;
        if (s == 0)
            c->gr[RA_REG] = 0; /* the next stop call sees the end */
    }
}

static uptr raise_from(Exception *e, Context *c, int which)
{
    uptr handler = 0;
    int r;

    if (exception_ours(e))
        e->private_1 =
            0; /* (raised again: libgcc_s would take it for a stop function) */
    r = phase_search(e, c, &handler);
    if (r == URC_FOREIGN)
        return foreign_function(which);
    if (r != URC_NO_REASON)
        return (uptr)r;
    e->private_1 = EXCEPTION_TAG;
    e->private_2 = handler;
    return (uptr)phase_cleanup(e, c);
}

/* the C halves of the assembly entry points, which pass the caller's registers */

VHIDDEN uptr vcc_unwind_raise(Exception *e, const uptr *regs)
{
    Context c;

    context_make(&c, regs);
    return raise_from(e, &c, FOREIGN_RAISE);
}

VHIDDEN uptr vcc_unwind_resume(Exception *e, const uptr *regs)
{
    Context c;

    if (!exception_ours(e))
        return foreign_function(FOREIGN_RESUME);
    context_make(&c, regs);
    if (exception_stop(e))
        return (uptr)phase_forced(e, &c);
    return (uptr)phase_cleanup(e, &c);
}

VHIDDEN uptr vcc_unwind_resume_or_rethrow(Exception *e, const uptr *regs)
{
    Context c;

    /* (an exception libgcc_s forces, or a new one: it tells them apart) */
    if (!exception_ours(e) && e->private_1)
        return foreign_function(FOREIGN_RETHROW);
    context_make(&c, regs);
    if (exception_ours(e) && exception_stop(e))
        return (uptr)phase_forced(e, &c);
    return raise_from(e, &c, FOREIGN_RETHROW);
}

VHIDDEN uptr vcc_unwind_forced(Exception *e, StopFunction stop, void *argument,
                               const uptr *regs)
{
    Context c;

    /* (one phase, whose cleanups run at once: nothing to start again) */
    if (foreign_find())
        return foreign[FOREIGN_FORCED];
    context_make(&c, regs);
    e->private_1 = EXCEPTION_TAG | (u64)(uptr)stop;
    e->private_2 = (u64)(uptr)argument;
    return (uptr)phase_forced(e, &c);
}

VHIDDEN uptr vcc_unwind_backtrace(int (*trace)(Context *, void *),
                                  void *argument, const uptr *regs)
{
    Context c;
    FrameInfo fi;

    if (foreign_wanted((uptr)trace))
        return foreign[FOREIGN_BACKTRACE];
    context_make(&c, regs);
    frame_info_start(&fi);
    for (;;) {
        int s;

        if (!frame_state(&c, &fi))
            return URC_END_OF_STACK;
        if (trace(&c, argument) != URC_NO_REASON)
            return URC_FATAL_PHASE1_ERROR;
        s = frame_step(&c, &fi);
        if (s == 0)
            return URC_END_OF_STACK;
        if (s < 0)
            return URC_FATAL_PHASE1_ERROR;
    }
}

/* ---- what personality routines ask of the context ---- */

uptr _Unwind_GetGR(Context *c, int index)
{
    if (c->owner != CONTEXT_OWNER)
        return ((uptr (*)(Context *, int))foreign_function(FOREIGN_GET_GR))(
            c, index);
    const u64 slot = register_slot((u64)index);
    return slot < NREG ? c->gr[slot] : 0;
}

void _Unwind_SetGR(Context *c, int index, uptr value)
{
    if (c->owner != CONTEXT_OWNER) {
        ((void (*)(Context *, int, uptr))foreign_function(FOREIGN_SET_GR))(
            c, index, value);
        return;
    }
    const u64 slot = register_slot((u64)index);
    if (slot < NREG)
        c->gr[slot] = value;
}

uptr _Unwind_GetIP(Context *c)
{
    if (c->owner != CONTEXT_OWNER)
        return ((uptr (*)(Context *))foreign_function(FOREIGN_GET_IP))(c);
    return c->gr[RA_REG];
}

uptr _Unwind_GetIPInfo(Context *c, int *before_insn)
{
    if (c->owner != CONTEXT_OWNER)
        return ((uptr (*)(Context *, int *))foreign_function(
            FOREIGN_GET_IP_INFO))(c, before_insn);
    *before_insn = c->exact;
    return c->gr[RA_REG];
}

void _Unwind_SetIP(Context *c, uptr value)
{
    if (c->owner != CONTEXT_OWNER) {
        ((void (*)(Context *, uptr))foreign_function(FOREIGN_SET_IP))(c, value);
        return;
    }
    c->gr[RA_REG] = value;
}

/* The stack pointer in the frame, at its call: the CFA of the frame it called.  That is what libgcc's
   gives, and glibc's stop function compares it with a frame's own stack pointer. */
uptr _Unwind_GetCFA(Context *c)
{
    if (c->owner != CONTEXT_OWNER)
        return ((uptr (*)(Context *))foreign_function(FOREIGN_GET_CFA))(c);
    return c->gr[SP_REG];
}

uptr _Unwind_GetLanguageSpecificData(Context *c)
{
    if (c->owner != CONTEXT_OWNER)
        return ((uptr (*)(Context *))foreign_function(FOREIGN_GET_LSDA))(c);
    return (uptr)c->lsda;
}

uptr _Unwind_GetRegionStart(Context *c)
{
    if (c->owner != CONTEXT_OWNER)
        return ((uptr (*)(Context *))foreign_function(FOREIGN_GET_START))(c);
    return c->start;
}

uptr _Unwind_GetDataRelBase(Context *c)
{
    if (c->owner != CONTEXT_OWNER)
        return ((uptr (*)(Context *))foreign_function(FOREIGN_GET_DATA_BASE))(
            c);
    return 0;
}

uptr _Unwind_GetTextRelBase(Context *c)
{
    if (c->owner != CONTEXT_OWNER)
        return ((uptr (*)(Context *))foreign_function(FOREIGN_GET_TEXT_BASE))(
            c);
    return 0;
}

void *_Unwind_FindEnclosingFunction(void *pc)
{
    Fde fde;

    fde.cie.entry = 0;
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
    const u8 *p;
    Reader r, table;
    uptr ip, start, landing_base;
    int before;
    u8 lp_enc, tt_enc, cs_enc;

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
    r = reader_open(p);
    lp_enc = take8(&r);
    if (lp_enc != 0xff && !take_encoded(lp_enc, &r, 0, start, &landing_base))
        return URC_FATAL_PHASE2_ERROR;
    tt_enc = take8(&r);
    if (tt_enc != 0xff)
        (void)take_uleb(&r);
    cs_enc = take8(&r);
    table = take_block(&r);
    while (table.p < table.end) {
        uptr cs_start, cs_length, cs_landing;

        if (!take_encoded(cs_enc, &table, 0, start, &cs_start) ||
            !take_encoded(cs_enc & 0x0f, &table, 0, start, &cs_length) ||
            !take_encoded(cs_enc, &table, 0, start, &cs_landing))
            return URC_FATAL_PHASE2_ERROR;
        (void)take_uleb(&table); /* the action */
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
    return URC_CONTINUE_UNWIND; /* (C has no terminate: a call no entry covers has no cleanup, as with libgcc) */
}
