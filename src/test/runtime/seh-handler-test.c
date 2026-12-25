/*
 * seh-handler-test: runtime/seh-handler.c on any x86-64 or arm64 host, against a stand-in for Windows' unwinder
 * and vcruntime: which handlers are active, and how often an exception object is destroyed, when a handler is
 * left by a C++ exception, by another kind of exception (an access violation that a __except
 * recovers from) and by its end.  The unwinding itself is Windows'.
 */
#include <setjmp.h>
#include <stdio.h>
#include <string.h>
#include "../../runtime/seh-handler.c"

/* the functions' image: their code is never run, so it is only addresses */
enum { FUNCTION = 0x100, PAD = 0x40, CALL = 0x10, FAULT = 0x30 };
static struct {
    /* one call site, 0x00 to 0x20, whose pad has a cleanup and catch (...) */
    _Alignas(4) vccrt_u8 table[32];
    ThrowInfo thrown;
} image = {
    .table = {0xff, 0x9b, 17, 1, 5, 0, 0x20, PAD, 1, 3, /* the actions: */ 0, 1, 1, 0},
};

static int throwing, destroyed;
static void *current, *current_context;
static FrameInfo *frames;
static jmp_buf recovered;
static void (*body)(Caught *caught);

int *__processing_throw(void)
{
    return &throwing;
}
void **__current_exception(void)
{
    return &current;
}
void **__current_exception_context(void)
{
    return &current_context;
}
FrameInfo *_CreateFrameInfo(FrameInfo *info, void *object)
{
    info->object = object;
    info->next = frames;
    frames = info;
    return info;
}
void _FindAndUnlinkFrame(FrameInfo *info)
{
    FrameInfo **at = &frames;
    while (*at && *at != info)
        at = &(*at)->next;
    if (*at)
        *at = info->next;
}
int _IsExceptionObjectToBeDestroyed(void *object)
{
    for (const FrameInfo *f = frames; f; f = f->next)
        if (f->object == object)
            return 0;
    return 1;
}
void __DestructExceptionObject(Record *record, unsigned char terminates)
{
    (void)record;
    (void)terminates;
    destroyed++;
}
void __std_terminate(void)
{
}

static int handled(Record *record, void *frame, vccrt_u32 flags, vccrt_u64 at)
{
    static const RuntimeFunction function = {.begin_address = FUNCTION};
    static const vccrt_u32 data[1] = {0};
    vccrt_u64 base = (vccrt_u64)&image;
    Dispatcher dispatch = {.control_pc = base + FUNCTION + at + 1,
                           .image_base = base,
                           .function_entry = &function,
                           .handler_data = data};
    record->flags = flags;
    return __vccxx_handler(record, frame, 0, &dispatch);
}
void RtlUnwindEx(void *frame, void *target, Record *record, void *value,
                 void *context, void *history)
{
    (void)target;
    (void)value;
    (void)context;
    (void)history;
    handled(record, frame, UNWINDING | TARGET_UNWIND, CALL);
}
void __vccxx_enter_pad(vccrt_u64 pad, const vccrt_u64 *context, Caught *caught,
                       vccrt_u64 selector)
{
    (void)pad;
    (void)context;
    (void)selector;
    __vccxx_begin_catch(caught);
    body(caught);
    longjmp(recovered, 1);
}
/* the cleanup of a call in a handler: the handler's end */
static Caught *cleaned;
void __vccxx_run_pad(vccrt_u64 pad, const vccrt_u64 *context)
{
    (void)pad;
    (void)context;
    if (cleaned)
        __vccxx_end_catch_unwinding(cleaned);
    cleaned = 0;
}

static Record thrown(void *object)
{
    Record record = {.code = CXX_EXCEPTION, .count = THROWN_COUNT};
    record.information[MAGIC] = FIRST_MAGIC;
    record.information[OBJECT] = (vccrt_u64)object;
    record.information[THROW_INFO] = (vccrt_u64)&image.thrown;
    record.information[IMAGE_BASE] = (vccrt_u64)&image;
    return record;
}
static char outer_frame, inner_frame;
/* `frame` catches an exception and runs `handler` */
static void caught(void *frame, void (*handler)(Caught *caught))
{
    int object;
    Record record = thrown(&object);
    body = handler;
    if (!setjmp(recovered))
        handled(&record, frame, 0, CALL);
}

/* an access violation leaves the handler: at an instruction of no call site */
static void faults(Caught *c)
{
    (void)c;
    Record record = {.code = 0xc0000005u};
    handled(&record, &outer_frame, 0, FAULT);
    handled(&record, &outer_frame, UNWINDING, FAULT);
}
/* ... at a call with a cleanup, which it does not run */
static void raises(Caught *c)
{
    cleaned = c;
    Record record = {.code = 0xe0001234u};
    handled(&record, &outer_frame, UNWINDING, CALL);
}
/* ... in a function that the handler of another called */
static void faults_inside(Caught *c)
{
    (void)c;
    Record record = {.code = 0xc0000005u};
    handled(&record, &inner_frame, UNWINDING, FAULT);
}
static void nested(Caught *c)
{
    (void)c;
    jmp_buf outside;
    memcpy(&outside, &recovered, sizeof outside);
    caught(&inner_frame, faults_inside);
    memcpy(&recovered, &outside, sizeof outside);
}
/* another C++ exception, whose cleanup ends the handler */
static void throws(Caught *c)
{
    int object;
    Record record = thrown(&object);
    cleaned = c;
    handled(&record, &outer_frame, UNWINDING, CALL);
}
static void ends(Caught *c)
{
    __vccxx_end_catch(c);
}

int main(void)
{
    static const struct {
        const char *name;
        void (*handler)(Caught *caught);
        int destroyed, active;
    } cases[] = {
        {"ends", ends, 1, 0},     {"throws", throws, 1, 0},
        {"faults", faults, 1, 0}, {"raises", raises, 1, 0},
        {"nested", nested, 1, 1},
    };
    int failed = 0;
    for (unsigned i = 0; i < sizeof cases / sizeof *cases; i++) {
        destroyed = 0;
        cleaned = 0;
        caught(&outer_frame, cases[i].handler);
        int active = innermost != 0;
        if (destroyed != cases[i].destroyed || active != cases[i].active ||
            throwing || (current != 0) != active || (frames != 0) != active) {
            printf("%s: destroyed %d, active %d, throwing %d, current %d, "
                   "frames %d\n",
                   cases[i].name, destroyed, active, throwing, current != 0,
                   frames != 0);
            failed = 1;
        }
        innermost = 0;
        frames = 0;
        current = 0;
    }
    return failed;
}
