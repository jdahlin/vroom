/*
 * __vccxx_handler: the language handler of a vcc function with landing pads on x86_64-pc-windows-msvc
 * and aarch64-pc-windows-msvc
 * (doc/PLAN-msvc.md, "Exceptions").  The function's .xdata names it (.seh_handler, UNW_FLAG_UHANDLER |
 * EHANDLER) and holds, as handler data, the RVA of the function's call-site table, the format of an
 * Itanium LSDA: 0xff, 0xff (or 0x9b and the type table's offset), 0x01, length, then per call site
 * (uleb128) the start, the length, the landing pad (0: none) and the action (0: a cleanup; else an
 * offset + 1 into the action table, records of a type index and the offset of the next, sleb128),
 * offsets from the function's first instruction; then the action table and the type table, whose
 * entries are 32-bit offsets, from the entry, of a cell holding the address of a HandlerType, 0:
 * catch (...).
 *
 * An exception is Microsoft's (code 0xe06d7363; ExceptionInformation: a magic number, the object, its
 * ThrowInfo, the image base), thrown by _CxxThrowException, and goes through the unwinder's two passes:
 *   - the search: a call site with a handler for one of the ThrowInfo's catchable types unwinds to the
 *     landing pad;
 *   - the unwind: a frame with a cleanup (a pad whose actions include 0) runs the pad as a function of
 *     its own (__vccxx_run_pad, seh-pad.S) that ends in _Unwind_Resume, a return to the handler.
 *
 * The object is in the frame that threw it and is never moved, so the landing pad that ends in a handler
 * runs on top of all the frames that were unwound (__vccxx_enter_pad): with its function's registers but
 * the stack below them.  The function sets its stack back when the handler has ended
 * (__vccxx_end_catch).  As the pad, rax (arm64: x0) is the Caught record and edx (w1) the type's index.
 *
 * What a handler has caught is in the state of Microsoft's library too (_CreateFrameInfo and
 * __current_exception), where `throw;`, std::current_exception() and the handlers of its own compiler
 * find it, as this handler finds theirs.
 */
#include "runtime-internal.h"

/* EXCEPTION_RECORD, RUNTIME_FUNCTION and DISPATCHER_CONTEXT, Windows' field names in lower case:
   https://learn.microsoft.com/en-us/cpp/build/exception-handling-x64
   https://learn.microsoft.com/en-us/cpp/build/arm64-exception-handling */
typedef struct Record {
    vccrt_u32 code, flags;
    struct Record *inner;
    void *address;
    vccrt_u32 count;
    vccrt_u64 information[15];
} Record;
typedef struct {
    vccrt_u32 begin_address;
#ifndef __aarch64__
    vccrt_u32 end_address;
#endif
    vccrt_u32 unwind_data;
} RuntimeFunction;
typedef struct {
    vccrt_u64 control_pc, image_base;
    const RuntimeFunction *function_entry;
    vccrt_u64 establisher_frame, target_ip;
    vccrt_u64 *context_record;
    void *language_handler;
    const vccrt_u32 *handler_data;
    void *history_table;
#ifdef __aarch64__
    vccrt_u32 scope_index;
    unsigned char control_pc_is_unwound;
    /* x19 to x29 and d8 to d15 of the frame */
    const vccrt_u64 *nonvolatile_registers;
#endif
} Dispatcher;

/* what a landing pad of the frame is entered with (seh-pad.S, seh-pad-arm64.S) */
static const vccrt_u64 *pad_registers(const Dispatcher *dispatch)
{
#ifdef __aarch64__
    return dispatch->nonvolatile_registers;
#else
    return dispatch->context_record;
#endif
}

enum { UNWINDING = 2, EXIT_UNWIND = 4, TARGET_UNWIND = 0x20 };
enum { CONTINUE_SEARCH = 1 };
/* Microsoft's compiler unwinds with STATUS_UNWIND_CONSOLIDATE, longjmp with STATUS_LONGJUMP */
enum {
    CXX_EXCEPTION = 0xe06d7363u,
    CONSOLIDATE = 0x80000029u,
    LONGJUMP = 0x80000026u
};
enum { FIRST_MAGIC = 0x19930520, LAST_MAGIC = 0x19930522 };
/* a C++ exception's information; ours when it unwinds has two more */
enum {
    MAGIC,
    OBJECT,
    THROW_INFO,
    IMAGE_BASE,
    THROWN_COUNT,
    CAUGHT = 4,
    SELECTOR,
    UNWIND_COUNT
};
/* the stack pointer in longjmp's _JUMP_BUFFER, which its record's first word points to */
#ifdef __aarch64__
enum { JUMP_SP = 14 };
#else
enum { JUMP_SP = 2 };
#endif

typedef struct {
    vccrt_u32 attributes, destructor, forward, catchable_types;
} ThrowInfo;
typedef struct {
    vccrt_u32 properties, descriptor;
    vccrt_i32 displacement, base_table, base_entry;
    vccrt_u32 size, copy;
} CatchableType;
enum { IS_SCALAR = 1 };
/* what a handler's type table has (microsoft-exceptions.cpp): const (1) and volatile (2), of what a
   pointer points to, as in ThrowInfo's attributes; and the type's descriptor without them */
typedef struct {
    vccrt_u32 attributes, descriptor;
} HandlerType;
/* a type's name in its descriptor, after two pointers */
enum { NAME = 16 };

typedef struct FrameInfo {
    void *object;
    struct FrameInfo *next;
} FrameInfo;

/* the exception a handler is entered for, in the frame of the search that found the handler */
typedef struct Caught {
    /* the object it is given (the generated code loads it): the exception object or a part of it, or
       `pointer`, one converted to the handler's type */
    void *object;
    void *pointer;
    struct Caught *outer;
    /* of the function the handler is in */
    void *frame;
    Record *record;
    void *context;
    Record *outer_record;
    void *outer_context;
    FrameInfo info;
    /* it is the exception being thrown again, which whoever catches it destroys */
    int rethrown;
} Caught;
/* the handlers of this module that are active */
static _Thread_local Caught *innermost;

extern void __vccxx_run_pad(vccrt_u64 pad, const vccrt_u64 *registers);
extern void __vccxx_enter_pad(vccrt_u64 pad, const vccrt_u64 *registers,
                              Caught *caught, vccrt_u64 selector);
extern void RtlUnwindEx(void *frame, void *target, Record *record, void *value,
                        void *context, void *history);
/* vcruntime's */
extern FrameInfo *_CreateFrameInfo(FrameInfo *info, void *object);
extern void _FindAndUnlinkFrame(FrameInfo *info);
extern int _IsExceptionObjectToBeDestroyed(void *object);
extern void __DestructExceptionObject(Record *record, unsigned char terminates);
extern void **__current_exception(void);
extern void **__current_exception_context(void);
extern int *__processing_throw(void);
extern void __std_terminate(void);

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

/* the call site of an address: its pad and action, and the tables */
typedef struct {
    vccrt_u64 pad, action;
    const vccrt_u8 *actions, *types;
} Site;

static int site_find(const Dispatcher *dispatch, Site *site)
{
    const vccrt_u8 *table =
        (const vccrt_u8 *)(dispatch->image_base + dispatch->handler_data[0]);
    vccrt_u64 start =
        dispatch->image_base + dispatch->function_entry->begin_address;
    vccrt_u64 ip = dispatch->control_pc - 1 - start;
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
            site->pad = 0;
            if (pad)
                site->pad = start + pad;
            site->action = action;
            site->actions = end;
            site->types = types;
            return pad != 0;
        }
    }
    return 0;
}

/* the type at index i (1-based) of the table: 0 for catch (...) */
static const HandlerType *handler_type(const vccrt_u8 *types, vccrt_i64 i)
{
    const vccrt_u8 *entry = types - 4 * i;
    vccrt_i32 offset = *(const vccrt_i32 *)entry;
    if (!offset)
        return 0;
    return *(const HandlerType *const *)(entry + offset);
}

/* the type of the exception that a handler for `caught` takes it as (each module has its own
   descriptors, so by name): none unless what a thrown pointer points to is as const as that */
static const CatchableType *
caught_as(const Record *thrown, const HandlerType *caught, vccrt_u64 image_base)
{
    vccrt_u64 base = thrown->information[IMAGE_BASE];
    const ThrowInfo *info = (const ThrowInfo *)thrown->information[THROW_INFO];
    const vccrt_u32 *types = (const vccrt_u32 *)(base + info->catchable_types);
    const char *name = (const char *)(image_base + caught->descriptor) + NAME;
    if (info->attributes & 3 & ~caught->attributes)
        return 0;
    for (vccrt_u32 k = 0; k < types[0]; k++) {
        const CatchableType *type =
            (const CatchableType *)(base + types[1 + k]);
        if (same_name(name, (const char *)(base + type->descriptor) + NAME))
            return type;
    }
    return 0;
}

/* the handler of the site that takes the exception: its type's index (0: none), and what it takes it
   as (none: catch (...)) */
static vccrt_i64 site_catch(const Site *site, const Record *thrown,
                            vccrt_u64 image_base, const CatchableType **type)
{
    if (!site->action)
        return 0;
    const vccrt_u8 *a = site->actions + site->action - 1;
    for (;;) {
        vccrt_i64 filter = sleb(&a);
        const vccrt_u8 *next = a;
        vccrt_i64 displacement = sleb(&a);
        *type = 0;
        if (filter > 0) {
            const HandlerType *caught = handler_type(site->types, filter);
            if (!caught)
                return filter;
            *type = caught_as(thrown, caught, image_base);
            if (*type)
                return filter;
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

/* where the part of the object at `from` that is caught as `type` is */
static char *converted(char *from, const CatchableType *type)
{
    char *to = from + type->displacement;
    if (type->base_table >= 0) {
        const char *table = *(const char **)(from + type->base_table);
        to += type->base_table + *(const vccrt_i32 *)(table + type->base_entry);
    }
    return to;
}

static void catch_object(Caught *c, char *object, const CatchableType *type)
{
    c->object = object;
    if (!type)
        return;
    if (!(type->properties & IS_SCALAR)) {
        c->object = converted(object, type);
        return;
    }
    if (type->size != sizeof(void *) ||
        (!type->displacement && type->base_table < 0))
        return;
    c->pointer = *(void **)object;
    if (c->pointer)
        c->pointer = converted(c->pointer, type);
    c->object = &c->pointer;
}

static void end_catch(Caught *c, int unwinding)
{
    Caught **at = &innermost;
    while (*at && *at != c)
        at = &(*at)->outer;
    if (*at)
        *at = c->outer;
    _FindAndUnlinkFrame(&c->info);
    if (!(unwinding && c->rethrown) &&
        _IsExceptionObjectToBeDestroyed(c->info.object))
        __DestructExceptionObject(c->record, 1);
    *__current_exception() = c->outer_record;
    *__current_exception_context() = c->outer_context;
}

static int is_cxx(const Record *record)
{
    return record->code == CXX_EXCEPTION && record->count >= THROWN_COUNT &&
           record->information[MAGIC] >= FIRST_MAGIC &&
           record->information[MAGIC] <= LAST_MAGIC;
}

static void search(Record *record, void *frame, void *context,
                   const Dispatcher *dispatch, const Site *site)
{
    Caught caught;
    Record unwind;
    const CatchableType *type = 0;
    if (!is_cxx(record))
        return;
    /* throw; */
    if (!record->information[THROW_INFO]) {
        record = *__current_exception();
        context = *__current_exception_context();
        if (!record || !is_cxx(record))
            return;
    }
    void *object = (void *)record->information[OBJECT];
    for (Caught *c = innermost; c; c = c->outer)
        if (c->frame == frame)
            c->rethrown = c->info.object == object;
    vccrt_i64 selector = site_catch(site, record, dispatch->image_base, &type);
    if (!selector)
        return;
    catch_object(&caught, object, type);
    caught.frame = frame;
    caught.record = record;
    caught.context = context;
    caught.info.object = object;
    caught.rethrown = 0;
    unwind.code = CXX_EXCEPTION;
    unwind.flags = 0;
    unwind.inner = 0;
    unwind.address = 0;
    unwind.count = UNWIND_COUNT;
    for (int i = 0; i < THROWN_COUNT; i++)
        unwind.information[i] = record->information[i];
    unwind.information[CAUGHT] = (vccrt_u64)&caught;
    unwind.information[SELECTOR] = (vccrt_u64)selector;
    RtlUnwindEx(frame, (void *)site->pad, &unwind, 0, dispatch->context_record,
                dispatch->history_table);
}

/* longjmp to the function at `frame`: the handlers of it that are left */
static void jumped(const Record *record, const void *frame)
{
    const vccrt_u64 *buffer = (const vccrt_u64 *)record->information[0];
    while (innermost && innermost->frame == frame &&
           (vccrt_u64)innermost < buffer[JUMP_SP])
        end_catch(innermost, 0);
}

/* the frame's cleanup, for a kind of exception that has one (another destroys nothing, as with /EHsc) */
static void clean_up(const Record *record, const Dispatcher *dispatch)
{
    Site site;
    if (record->code != CXX_EXCEPTION && record->code != CONSOLIDATE &&
        record->code != LONGJUMP)
        return;
    if (!site_find(dispatch, &site) || !site_cleanup(&site))
        return;
    /* std::uncaught_exceptions(), until the cleanup ends */
    ++*__processing_throw();
    __vccxx_run_pad(site.pad, pad_registers(dispatch));
    --*__processing_throw();
}

/* the function at `frame` is left: its handlers that no cleanup of it has ended (by another kind of
   exception, or from an instruction that is no call), whose records are on the stack that goes */
static void left(const void *frame)
{
    Caught *c = innermost;
    while (c) {
        Caught *outer = c->outer;
        if (c->frame == frame)
            end_catch(c, 1);
        c = outer;
    }
}

int __vccxx_handler(Record *record, void *frame, void *context,
                    const Dispatcher *dispatch)
{
    Site site;
    if (!(record->flags & (UNWINDING | EXIT_UNWIND))) {
        if (site_find(dispatch, &site))
            search(record, frame, context, dispatch, &site);
        return CONTINUE_SEARCH;
    }
    /* (only a C++ exception can be the one a handler threw again) */
    if (record->code != CXX_EXCEPTION && record->code != CONSOLIDATE)
        for (Caught *c = innermost; c; c = c->outer)
            if (c->frame == frame)
                c->rethrown = 0;
    if (!(record->flags & TARGET_UNWIND)) {
        clean_up(record, dispatch);
        left(frame);
    } else if (record->code == LONGJUMP) {
        /* TODO: #2147 cleanups of functions inlined into the target frame do
           not run */
        jumped(record, frame);
    } else if (record->code == CXX_EXCEPTION && record->count == UNWIND_COUNT &&
               site_find(dispatch, &site)) {
        /* (until the handler begins) */
        ++*__processing_throw();
        __vccxx_enter_pad(site.pad, pad_registers(dispatch),
                          (Caught *)record->information[CAUGHT],
                          record->information[SELECTOR]);
    }
    return CONTINUE_SEARCH;
}

void __vccxx_begin_catch(Caught *c)
{
    --*__processing_throw();
    c->outer = innermost;
    innermost = c;
    _CreateFrameInfo(&c->info, c->info.object);
    void **record = __current_exception();
    void **context = __current_exception_context();
    c->outer_record = *record;
    c->outer_context = *context;
    *record = c->record;
    *context = c->context;
}

/* the handler's end, by any way but an exception */
void __vccxx_end_catch(Caught *c)
{
    end_catch(c, 0);
}

/* ... by an exception: this one again, or another */
void __vccxx_end_catch_unwinding(Caught *c)
{
    end_catch(c, 1);
}

/* [except.terminate]: an exception that must not leave where it was thrown is handled, and
   std::terminate called */
void __vccxx_terminate(Caught *c)
{
    __vccxx_begin_catch(c);
    __std_terminate();
}
