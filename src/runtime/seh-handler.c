/*
 * __vccxx_handler: the language handler of a vcc function with cleanups on x86_64-pc-windows-msvc
 * (doc/PLAN-msvc.md EW2).  The function's .xdata names it (.seh_handler, UNW_FLAG_UHANDLER |
 * EHANDLER) and holds, as handler data, the RVA of the function's call-site table, the format of
 * an Itanium LSDA: 0xff, 0xff (or 0x9b and the type table's offset), 0x01, length, then per call site (uleb128) the start,
 * the length, the landing pad (0: none) and the action (0: a cleanup), offsets from the
 * function's first instruction.
 *
 * An exception of cl.exe's (or any other) unwinds through the frame: the unwinder calls the handler
 * with EXCEPTION_UNWINDING in the record's flags.  The handler finds the call site of the frame's
 * return address and, for a cleanup, runs the pad as a function of its own (__vccxx_run_pad,
 * seh-pad.S: the frame's registers, the pad's stack below the unwinder's), which ends in
 * _Unwind_Resume, a return to the handler; the unwind goes on to the next frame.  No catch here
 * (EW3).
 */
#include "runtime-internal.h"

typedef struct {
    vccrt_u32 begin, end, unwind;
} Function;
typedef struct {
    vccrt_u64 control_pc, image_base;
    const Function *function;
    vccrt_u64 frame, target_ip;
    const vccrt_u64 *context;
    void *language_handler;
    const vccrt_u32 *handler_data;
} Dispatcher;

enum { UNWINDING = 2, EXIT_UNWIND = 4, TARGET_UNWIND = 0x20 };
enum { CONTINUE_SEARCH = 1 };

extern void __vccxx_run_pad(vccrt_u64 pad, const vccrt_u64 *context);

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

int __vccxx_handler(const vccrt_u32 *record, void *frame,
                    const vccrt_u64 *context, const Dispatcher *dispatch)
{
    (void)frame;
    if (!(record[1] & (UNWINDING | EXIT_UNWIND)) || (record[1] & TARGET_UNWIND))
        return CONTINUE_SEARCH;
    const vccrt_u8 *table =
        (const vccrt_u8 *)(dispatch->image_base + dispatch->handler_data[0]);
    vccrt_u64 start = dispatch->image_base + dispatch->function->begin;
    vccrt_u64 ip = dispatch->control_pc - 1 - start;
    /* 0xff (no start), then no types (0xff) or the type table's encoding and offset */
    const vccrt_u8 *p = table + 2;
    if (table[0] != 0xff || (table[1] != 0xff && table[1] != 0x9b))
        return CONTINUE_SEARCH;
    if (table[1] == 0x9b)
        uleb(&p);
    if (*p++ != 1)
        return CONTINUE_SEARCH;
    vccrt_u64 length = uleb(&p);
    const vccrt_u8 *end = p + length;
    while (p < end) {
        vccrt_u64 begin = uleb(&p), size = uleb(&p), pad = uleb(&p),
                  action = uleb(&p);
        if (ip >= begin && ip < begin + size) {
            if (pad && !action)
                __vccxx_run_pad(start + pad, context);
            break;
        }
    }
    return CONTINUE_SEARCH;
}
