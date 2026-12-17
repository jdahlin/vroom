/*
 * __vccxx_handler: the language handler of a vcc function with landing pads on x86_64-pc-windows-msvc
 * (doc/PLAN-msvc.md EW2, EW3).  The function's .xdata names it (.seh_handler, UNW_FLAG_UHANDLER |
 * EHANDLER) and holds, as handler data, the RVA of the function's call-site table, the format of an
 * Itanium LSDA: 0xff, 0xff (or 0x9b and the type table's offset), 0x01, length, then per call site
 * (uleb128) the start, the length, the landing pad (0: none) and the action (0: a cleanup; else an
 * offset + 1 into the action table, records of a type index and the offset of the next, sleb128),
 * offsets from the function's first instruction; then the action table and the type table, whose
 * entries are 32-bit offsets, from the entry, of a cell holding the address of the type's descriptor
 * (??_R0: type_info, whose name follows 16 bytes in), 0: catch (...).
 *
 * An exception of cl.exe's (code 0xe06d7363, ExceptionInformation: the object, its ThrowInfo, the
 * image base) goes through two passes of the unwinder:
 *   - the search: a call site with a catch whose type is one of the ThrowInfo's catchable types
 *     (by name: each module has its own descriptors) copies the object to the heap, and unwinds to the
 *     landing pad (RtlUnwindEx), which gets the copy's header in rax and the type's index in edx, as an
 *     Itanium personality routine's pad does;
 *   - the unwind: a frame with a cleanup (a pad whose actions include 0) runs the pad as a function of
 *     its own (__vccxx_run_pad, seh-pad.S) that ends in _Unwind_Resume, a return to the handler.
 * __cxa_begin_catch, __cxa_end_catch and __cxa_rethrow keep the caught copies on a stack per thread;
 * __cxa_throw gives the exception to _CxxThrowException.  An exception of other kinds is only
 * unwound through.  No exception specifications or noexcept (EW4).
 */
#include "runtime-internal.h"

/* RUNTIME_FUNCTION and DISPATCHER_CONTEXT, Windows' field names in lower case:
   https://learn.microsoft.com/en-us/cpp/build/exception-handling-x64 */
typedef struct {
    vccrt_u32 begin_address, end_address, unwind_data;
} RuntimeFunction;
typedef struct {
    vccrt_u64 control_pc, image_base;
    const RuntimeFunction *function_entry;
    vccrt_u64 establisher_frame, target_ip;
    vccrt_u64 *context_record;
    void *language_handler;
    const vccrt_u32 *handler_data;
    void *history_table;
} Dispatcher;

enum { UNWINDING = 2, EXIT_UNWIND = 4, TARGET_UNWIND = 0x20 };
enum { CONTINUE_SEARCH = 1 };
enum { CXX_EXCEPTION = 0xe06d7363u, CXX_MAGIC = 0x19930522u };
/* the record's ExceptionInformation, from the 64-bit word 4; the handler's own words are the last */
enum { INFO = 4, SELECTOR_WORD = INFO + 10 };
/* CONTEXT's Rax and Rdx as 64-bit words */
enum { CONTEXT_RAX = 0x78 / 8, CONTEXT_RDX = 0x88 / 8 };

extern void __vccxx_run_pad(vccrt_u64 pad, const vccrt_u64 *context);
extern void RtlUnwindEx(void *frame, void *target, void *record, void *value,
                        void *context, void *history);
extern void RaiseException(vccrt_u32 code, vccrt_u32 flags, vccrt_u32 count,
                           const vccrt_u64 *information);
extern void _CxxThrowException(void *object, const void *info);
extern void *malloc(vccrt_u64);
extern void abort(void);
extern void free(void *);

/* an exception object vcc's own throw built (__cxa_allocate_exception; the object follows): the handlers
   that catch it take it over, so it is not copied.  refs: the handlers holding it; rethrown: in flight
   again after `throw;`, so the last holder leaves it alive for whoever catches it next */
typedef struct Thrown {
    struct Thrown *next;
    void *object;
    vccrt_u32 refs, rethrown;
} Thrown;
static _Thread_local Thrown *thrown_live;

static Thrown *thrown_find(const void *object)
{
    Thrown *t = thrown_live;
    while (t && t->object != object)
        t = t->next;
    return t;
}

static void thrown_release(Thrown *t)
{
    Thrown **at = &thrown_live;
    while (*at && *at != t)
        at = &(*at)->next;
    if (*at)
        *at = t->next;
    free(t);
}

/* a caught exception; a copy of another runtime's object follows */
typedef struct Caught {
    struct Caught *next;
    void *
        allocation; /* what malloc returned: the object is aligned past the header */
    void *adjusted, *object;
    Thrown *thrown; /* vcc's own object, else 0: the copy */
    const vccrt_u32 *info;
    vccrt_u64 image_base;
} Caught;
static _Thread_local Caught *caught_top;

static vccrt_u64 uleb(const vccrt_u8 **p)
{
    vccrt_u64 value = 0;
    unsigned shift = 0;
    vccrt_u8 b;
    do {
        b = *(*p)++;
        value |= (vccrt_u64)(b & 0x7f) << shift;
        shift += 7;
    } while (b & 0x80);
    return value;
}

static vccrt_i64 sleb(const vccrt_u8 **p)
{
    vccrt_i64 value = 0;
    unsigned shift = 0;
    vccrt_u8 b;
    do {
        b = *(*p)++;
        value |= (vccrt_i64)(b & 0x7f) << shift;
        shift += 7;
    } while (b & 0x80);
    if (shift < 64 && (b & 0x40))
        value |= -((vccrt_i64)1 << shift);
    return value;
}

static int same_name(const char *a, const char *b)
{
    while (*a && *a == *b)
        a++, b++;
    return *a == *b;
}

/* whether a handler for the type named `caught` takes a thrown type named `thrown`: the same name, or
   for a pointer ".PE" cv X the qualification conversion that adds const (A: none, B: const) */
static int handler_matches(const char *caught, const char *thrown)
{
    if (same_name(caught, thrown))
        return 1;
    if (caught[0] == '.' && caught[1] == 'P' && caught[2] == 'E' &&
        thrown[0] == '.' && thrown[1] == 'P' && thrown[2] == 'E' &&
        thrown[3] == 'A' && caught[3] == 'B')
        return same_name(caught + 4, thrown + 4);
    return 0;
}

/* the call site of an address: its pad and action, and the tables */
typedef struct {
    vccrt_u64 pad, action;
    const vccrt_u8 *actions, *types;
} Site;

static int site_find(const Dispatcher *dispatch, Site *site)
{
    const vccrt_u8 *table =
        (const vccrt_u8 *)(dispatch->image_base + dispatch->handler_data[0]);
    vccrt_u64 ip =
        dispatch->control_pc - 1 -
        (dispatch->image_base + dispatch->function_entry->begin_address);
    const vccrt_u8 *p = table + 2;
    const vccrt_u8 *types = 0;
    if (table[0] != 0xff || (table[1] != 0xff && table[1] != 0x9b))
        return 0;
    if (table[1] == 0x9b) {
        vccrt_u64 offset = uleb(&p);
        types = p + offset;
    }
    if (*p++ != 1)
        return 0;
    vccrt_u64 length = uleb(&p);
    const vccrt_u8 *end = p + length;
    while (p < end) {
        vccrt_u64 begin = uleb(&p), size = uleb(&p), pad = uleb(&p),
                  action = uleb(&p);
        if (ip >= begin && ip < begin + size) {
            site->pad = pad;
            site->action = action;
            site->actions = end;
            site->types = types;
            return 1;
        }
    }
    return 0;
}

/* the descriptor of type index i (1-based) of the table: 0 for catch (...) */
static const char *type_name(const vccrt_u8 *types, vccrt_i64 i)
{
    const vccrt_u8 *entry = types - 4 * i;
    vccrt_i32 offset = *(const vccrt_i32 *)entry;
    if (!offset)
        return 0;
    const vccrt_u8 *const *cell = (const vccrt_u8 *const *)(entry + offset);
    return (const char *)*cell + 16;
}

/* a catch of the site that takes the exception: its type index (0: none), and the catchable type */
static vccrt_i64 site_catch(const Site *site, const vccrt_u64 *information,
                            const vccrt_u32 **catchable)
{
    const vccrt_u32 *info = (const vccrt_u32 *)information[2];
    vccrt_u64 base = information[3];
    const vccrt_u32 *array = (const vccrt_u32 *)(base + info[3]);
    const vccrt_u8 *a = site->actions + site->action - 1;
    for (;;) {
        const vccrt_u8 *at = a;
        vccrt_i64 filter = sleb(&a);
        const vccrt_u8 *next = a;
        vccrt_i64 displacement = sleb(&a);
        if (filter > 0) {
            const char *name = type_name(site->types, filter);
            for (vccrt_u32 k = 0; k < array[0]; k++) {
                const vccrt_u32 *ct = (const vccrt_u32 *)(base + array[1 + k]);
                if (!name ||
                    handler_matches(name, (const char *)(base + ct[1]) + 16)) {
                    *catchable = ct;
                    return filter;
                }
            }
        }
        (void)at;
        if (filter < 0) {
            /* an exception specification: the 0-terminated list of the types allowed; a type none of them
               matches is what the pad is for (it calls the unexpected handler) */
            const vccrt_u8 *list = site->types + (-filter - 1);
            int allowed = 0;
            for (vccrt_u64 t = uleb(&list); t && !allowed; t = uleb(&list)) {
                const char *name = type_name(site->types, (vccrt_i64)t);
                for (vccrt_u32 k = 0; k < array[0]; k++) {
                    const vccrt_u32 *ct =
                        (const vccrt_u32 *)(base + array[1 + k]);
                    if (name &&
                        same_name(name, (const char *)(base + ct[1]) + 16))
                        allowed = 1;
                }
            }
            if (!allowed) {
                *catchable = (const vccrt_u32 *)(base + array[1]);
                return filter;
            }
        }
        if (!displacement)
            return 0;
        a = next + displacement;
    }
}

/* whether the site's actions include a cleanup */
static int site_cleanup(const Site *site)
{
    if (!site->action)
        return 1;
    const vccrt_u8 *a = site->actions + site->action - 1;
    for (;;) {
        vccrt_i64 filter = sleb(&a);
        const vccrt_u8 *next = a;
        vccrt_i64 displacement = sleb(&a);
        if (!filter)
            return 1;
        if (!displacement)
            return 0;
        a = next + displacement;
    }
}

int __vccxx_handler(vccrt_u32 *record, void *frame, vccrt_u64 *context,
                    const Dispatcher *dispatch)
{
    vccrt_u64 *words = (vccrt_u64 *)record;
    vccrt_u32 flags = record[1];
    Site site;
    if (!site_find(dispatch, &site))
        return CONTINUE_SEARCH;
    if (flags & TARGET_UNWIND) {
        /* the landing frame: the pad reads the type index in edx, rax is the copy */
        context[CONTEXT_RDX] = words[SELECTOR_WORD];
        return CONTINUE_SEARCH;
    }
    if (!(flags & (UNWINDING | EXIT_UNWIND))) {
        const vccrt_u32 *ct;
        if (record[0] != CXX_EXCEPTION || !site.pad || !site.action ||
            record[6] < 4)
            return CONTINUE_SEARCH;
        vccrt_i64 selector = site_catch(&site, words + INFO, &ct);
        if (!selector)
            return CONTINUE_SEARCH;
        /* vcc's own object is taken as it is.  Another's lives in the thrower's frame, which the unwind
           leaves: the complete object is copied (the first catchable is the thrown type itself), by its
           copy constructor when it has one; the catch takes the subobject at the catchable's offset */
        const vccrt_u64 thrown_base = words[INFO + 3];
        const vccrt_u32 *array =
            (const vccrt_u32 *)(thrown_base +
                                ((const vccrt_u32 *)words[INFO + 2])[3]);
        const vccrt_u32 *whole = (const vccrt_u32 *)(thrown_base + array[1]);
        vccrt_u64 size = whole[5];
        char *from = (char *)words[INFO + 1];
        Thrown *own = thrown_find(from);
        /* the object is aligned to 16 (what malloc gives) past the header, whatever its size */
        char *allocation = malloc(sizeof(Caught) + (own ? 0 : size + 16));
        Caught *c = (Caught *)allocation;
        c->allocation = allocation;
        char *copy = (char *)(((vccrt_u64)(c + 1) + 15) & ~(vccrt_u64)15);
        c->thrown = own;
        if (own) {
            own->refs++;
            own->rethrown = 0;
            copy = from;
        } else if (whole[6])
            ((void *(*)(void *, const void *))(thrown_base + whole[6]))(copy,
                                                                        from);
        else
            for (vccrt_u64 i = 0; i < size; i++)
                copy[i] = from[i];
        c->object = copy;
        c->adjusted = copy + (vccrt_i32)ct[2];
        if ((vccrt_i32)ct[3] >= 0) {
            /* a virtual base (a foreign record): the vbtable pointer is at pdisp, the base's offset in it at vdisp */
            const char *where = copy + (vccrt_i32)ct[2] + (vccrt_i32)ct[3];
            const vccrt_i32 *vbtable = *(const vccrt_i32 **)where;
            c->adjusted = (char *)where + vbtable[(vccrt_i32)ct[4] / 4];
        }
        /* a handler for a pointer type is given the pointer, not the object that holds it
           (the descriptor's name is "." and the decorated name: a pointer's starts with P, a class's with ?A) */
        const char *caught = 0;
        if (selector > 0)
            caught = type_name(site.types, selector);
        if (caught && caught[1] == 'P' && size >= 8) {
            /* the pointer is read from the object, then adjusted to the base it converts to */
            char *pointee = *(char **)copy;
            if (pointee && (vccrt_i32)ct[2])
                pointee += (vccrt_i32)ct[2];
            c->adjusted = pointee;
        }
        c->info = (const vccrt_u32 *)words[INFO + 2];
        c->image_base = words[INFO + 3];
        words[SELECTOR_WORD] = (vccrt_u64)selector;
        RtlUnwindEx(frame,
                    (void *)(dispatch->image_base +
                             dispatch->function_entry->begin_address +
                             site.pad),
                    record, c, context, dispatch->history_table);
        return CONTINUE_SEARCH;
    }
    if (site.pad && site_cleanup(&site))
        __vccxx_run_pad(dispatch->image_base +
                            dispatch->function_entry->begin_address + site.pad,
                        context);
    return CONTINUE_SEARCH;
}

/* an exception left a function that does not allow it: the unexpected handler is std::terminate */
void __cxa_call_unexpected(void *exception)
{
    (void)exception;
    abort();
}

/* the object is aligned to 16 (what malloc gives) past the header */
void *__cxa_allocate_exception(vccrt_u64 size)
{
    Thrown *t = malloc(sizeof(Thrown) + size + 16);
    if (!t)
        abort();
    t->object = (void *)(((vccrt_u64)(t + 1) + 15) & ~(vccrt_u64)15);
    t->refs = 0;
    t->rethrown = 0;
    t->next = thrown_live;
    thrown_live = t;
    return t->object;
}

/* the object's initialization threw */
void __cxa_free_exception(void *object)
{
    Thrown *t = thrown_find(object);
    if (t)
        thrown_release(t);
}

/* the type is the ThrowInfo; the destructor is in it */
void __cxa_throw(void *object, const void *info, void *destructor)
{
    (void)destructor;
    _CxxThrowException(object, info);
}

void *__cxa_begin_catch(void *exception)
{
    Caught *c = exception;
    c->next = caught_top;
    caught_top = c;
    return c->adjusted;
}

void __cxa_end_catch(void)
{
    Caught *c = caught_top;
    if (!c)
        return;
    caught_top = c->next;
    Thrown *own = c->thrown;
    if (own && (--own->refs || own->rethrown)) {
        free(c->allocation);
        return;
    }
    if (c->info[1])
        ((void (*)(void *))(c->image_base + c->info[1]))(c->object);
    if (own)
        thrown_release(own);
    free(c->allocation);
}

void __cxa_rethrow(void)
{
    Caught *c = caught_top;
    if (!c)
        abort(); /* [except.throw]/4: no exception is being handled */
    if (c->thrown)
        c->thrown->rethrown = 1;
    vccrt_u64 information[4] = {CXX_MAGIC, (vccrt_u64)c->object,
                                (vccrt_u64)c->info, c->image_base};
    RaiseException(CXX_EXCEPTION, 1, 4, information);
}
