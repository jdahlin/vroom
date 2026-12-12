/*
 * What the Itanium C++ ABI's object model needs of a runtime on the MSVC
 * target, where there is no libc++abi (vcc's lowering writes Itanium-style
 * vtables and type_info objects there for now; the Microsoft RTTI scheme is
 * not written yet, doc/PLAN-msvc.md):
 *   - __dso_handle and __cxa_atexit, with the registered functions run at
 *     exit in reverse order, from the CRT's pre-terminator table (.CRT$XPU,
 *     which the CRT's exit processing walks: no call into the C library);
 *   - __cxa_pure_virtual and __cxa_deleted_virtual, which stop the program;
 *   - the vtables the compiler's type_info objects point into
 *     (__class_type_info, __si_class_type_info, __vmi_class_type_info).
 *     They hold no function: nothing here does a dynamic_cast.
 */
#include "runtime-internal.h"

char __dso_handle;

enum { ATEXIT_MAX = 1024 };
static struct {
    void (*function)(void *);
    void *argument;
} registered[ATEXIT_MAX];
static unsigned registered_count;

int __cxa_atexit(void (*function)(void *), void *argument, void *dso)
{
    (void)dso;
    unsigned i = __atomic_fetch_add(&registered_count, 1, __ATOMIC_ACQ_REL);
    if (i >= ATEXIT_MAX) {
        __atomic_fetch_sub(&registered_count, 1, __ATOMIC_ACQ_REL);
        return -1;
    }
    registered[i].function = function;
    registered[i].argument = argument;
    return 0;
}

static void cxa_atexit_run(void)
{
    unsigned i = __atomic_load_n(&registered_count, __ATOMIC_ACQUIRE);
    while (i--)
        registered[i].function(registered[i].argument);
}

#ifdef _WIN32
__attribute__((used, section(".CRT$XPU"))) static void (*cxa_atexit_hook)(
    void) = cxa_atexit_run;
#endif

void __cxa_pure_virtual(void)
{
    __builtin_trap();
}
void __cxa_deleted_virtual(void)
{
    __builtin_trap();
}

void *_ZTVN10__cxxabiv117__class_type_infoE[8];
void *_ZTVN10__cxxabiv120__si_class_type_infoE[8];
void *_ZTVN10__cxxabiv121__vmi_class_type_infoE[8];
