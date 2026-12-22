/* The C++ run time a native test program needs from outside the compiler (glibc has the C part):
   the replaceable allocation functions ([new.delete]), by their Itanium names, the ABI's pure and deleted
   virtual slots and the one-thread static-initialization guards.  All weak, so a program's own
   replacement ([replacement.functions]) wins.  new never returns null: out of memory is abort(). */
#include <stddef.h>
#include <stdlib.h>

#ifdef _WIN32
/* the UCRT has no posix_memalign, and free() cannot take what _aligned_malloc returns: new and delete pair them */
void *_aligned_malloc(size_t, size_t);
void _aligned_free(void *);
#define release_memory _aligned_free
#else
int posix_memalign(void **, size_t, size_t);
#define release_memory free
#endif

static void *allocate(size_t size, size_t alignment)
{
	void *p = 0;
	if (alignment < 16)
		alignment = 16;
#ifdef _WIN32
	p = _aligned_malloc(size ? size : 1, alignment);
	if (!p)
		abort();
#else
	if (posix_memalign(&p, alignment, size ? size : 1))
		abort();
#endif
	return p;
}

#define WEAK __attribute__((weak))
#ifdef _WIN32 /* (size_t is unsigned long long there: y, not m, [abi:mangle.builtin-type]) */
#define _Znwm _Znwy
#define _Znam _Znay
#define _ZnwmSt11align_val_t _ZnwySt11align_val_t
#define _ZnamSt11align_val_t _ZnaySt11align_val_t
#define _ZdlPvm _ZdlPvy
#define _ZdaPvm _ZdaPvy
#define _ZdlPvmSt11align_val_t _ZdlPvySt11align_val_t
#define _ZdaPvmSt11align_val_t _ZdaPvySt11align_val_t
#endif
WEAK void *_Znwm(size_t n) { return allocate(n, 16); }
WEAK void *_Znam(size_t n) { return allocate(n, 16); }
WEAK void *_ZnwmSt11align_val_t(size_t n, size_t a) { return allocate(n, a); }
WEAK void *_ZnamSt11align_val_t(size_t n, size_t a) { return allocate(n, a); }
WEAK void _ZdlPv(void *p) { release_memory(p); }
WEAK void _ZdaPv(void *p) { release_memory(p); }
/* the sized and aligned forms call the plain ones ([new.delete.single]/[new.delete.array]): a program that
   replaces only operator delete(void *) sees every delete */
WEAK void _ZdlPvm(void *p, size_t n) { (void)n; _ZdlPv(p); }
WEAK void _ZdaPvm(void *p, size_t n) { (void)n; _ZdaPv(p); }
WEAK void _ZdlPvSt11align_val_t(void *p, size_t a) { (void)a; _ZdlPv(p); }
WEAK void _ZdaPvSt11align_val_t(void *p, size_t a) { (void)a; _ZdaPv(p); }
WEAK void _ZdlPvmSt11align_val_t(void *p, size_t n, size_t a) { (void)n; (void)a; _ZdlPv(p); }
WEAK void _ZdaPvmSt11align_val_t(void *p, size_t n, size_t a) { (void)n; (void)a; _ZdaPv(p); }

#ifndef _WIN32 /* (Windows: runtime/cxa-support.c has these and __cxa_atexit) */
WEAK void __cxa_pure_virtual(void) { abort(); }
WEAK void __cxa_deleted_virtual(void) { abort(); }
WEAK void *__dso_handle = &__dso_handle;
#endif
WEAK int __cxa_guard_acquire(unsigned long long *g) { return !*(unsigned char *)g; }
WEAK void __cxa_guard_release(unsigned long long *g) { *(unsigned char *)g = 1; }
WEAK void __cxa_guard_abort(unsigned long long *g) { (void)g; }
