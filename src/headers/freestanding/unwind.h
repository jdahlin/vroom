/*
 * vcc's <unwind.h>: the interface to the stack unwinder, for a language's
 * run-time library and for programs that list their callers.
 *
 * Written from the Itanium C++ ABI, "Exception Handling", level I (1.2 to 1.6),
 * and the Linux Standard Base Core Specification, "Interfaces for libgcc_s",
 * which adds _Unwind_Backtrace, _Unwind_GetCFA, _Unwind_GetIPInfo,
 * _Unwind_FindEnclosingFunction and _Unwind_Resume_or_Rethrow.
 */
#ifndef __VCC_UNWIND_H
#define __VCC_UNWIND_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef uintptr_t _Unwind_Word;
typedef intptr_t _Unwind_Sword;
typedef uintptr_t _Unwind_Ptr;
typedef uintptr_t _Unwind_Internal_Ptr;
typedef uint64_t _Unwind_Exception_Class;

/* 1.2.1 */
typedef enum {
    _URC_NO_REASON = 0,
    _URC_FOREIGN_EXCEPTION_CAUGHT = 1,
    _URC_FATAL_PHASE2_ERROR = 2,
    _URC_FATAL_PHASE1_ERROR = 3,
    _URC_NORMAL_STOP = 4,
    _URC_END_OF_STACK = 5,
    _URC_HANDLER_FOUND = 6,
    _URC_INSTALL_CONTEXT = 7,
    _URC_CONTINUE_UNWIND = 8
} _Unwind_Reason_Code;

/* 1.6.2 */
typedef int _Unwind_Action;
#define _UA_SEARCH_PHASE 1
#define _UA_CLEANUP_PHASE 2
#define _UA_HANDLER_FRAME 4
#define _UA_FORCE_UNWIND 8
#define _UA_END_OF_STACK 16

/* 1.2.2: "double-word aligned", which is the largest alignment of the target */
struct _Unwind_Exception;
struct _Unwind_Context;

typedef void (*_Unwind_Exception_Cleanup_Fn)(_Unwind_Reason_Code reason,
                                             struct _Unwind_Exception *object);

struct _Unwind_Exception {
    _Unwind_Exception_Class exception_class;
    _Unwind_Exception_Cleanup_Fn exception_cleanup;
#if defined(__SEH__) && !defined(__USING_SJLJ_EXCEPTIONS__)
    /* (Windows' own unwinder keeps more there) */
    _Unwind_Word private_[6];
#else
    _Unwind_Word private_1;
    _Unwind_Word private_2;
#endif
} __attribute__((__aligned__));

/* 1.6.1: a language's personality routine */
typedef _Unwind_Reason_Code (*_Unwind_Personality_Fn)(
    int version, _Unwind_Action actions, _Unwind_Exception_Class,
    struct _Unwind_Exception *object, struct _Unwind_Context *context);

/* 1.3: raising an exception */
typedef _Unwind_Reason_Code (*_Unwind_Stop_Fn)(int version,
                                               _Unwind_Action actions,
                                               _Unwind_Exception_Class,
                                               struct _Unwind_Exception *object,
                                               struct _Unwind_Context *context,
                                               void *argument);

_Unwind_Reason_Code _Unwind_RaiseException(struct _Unwind_Exception *object);
_Unwind_Reason_Code _Unwind_ForcedUnwind(struct _Unwind_Exception *object,
                                         _Unwind_Stop_Fn stop, void *argument);
_Unwind_Reason_Code _Unwind_Resume_or_Rethrow(struct _Unwind_Exception *object);
void _Unwind_Resume(struct _Unwind_Exception *object)
    __attribute__((__noreturn__));
void _Unwind_DeleteException(struct _Unwind_Exception *object);

/* 1.4: a frame's registers and description */
_Unwind_Word _Unwind_GetGR(struct _Unwind_Context *context, int index);
void _Unwind_SetGR(struct _Unwind_Context *context, int index,
                   _Unwind_Word value);
_Unwind_Ptr _Unwind_GetIP(struct _Unwind_Context *context);
_Unwind_Ptr _Unwind_GetIPInfo(struct _Unwind_Context *context,
                              int *before_instruction);
void _Unwind_SetIP(struct _Unwind_Context *context, _Unwind_Ptr value);
_Unwind_Word _Unwind_GetCFA(struct _Unwind_Context *context);
/* (void *, as every implementation has it: the ABI's text says uint64) */
void *_Unwind_GetLanguageSpecificData(struct _Unwind_Context *context);
_Unwind_Ptr _Unwind_GetRegionStart(struct _Unwind_Context *context);
_Unwind_Ptr _Unwind_GetDataRelBase(struct _Unwind_Context *context);
_Unwind_Ptr _Unwind_GetTextRelBase(struct _Unwind_Context *context);

/* listing the callers */
typedef _Unwind_Reason_Code (*_Unwind_Trace_Fn)(struct _Unwind_Context *context,
                                                void *argument);
_Unwind_Reason_Code _Unwind_Backtrace(_Unwind_Trace_Fn trace, void *argument);
void *_Unwind_FindEnclosingFunction(void *pc);

#ifdef __cplusplus
}
#endif

#endif
