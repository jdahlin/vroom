/*
 * __dso_handle and the end of a shared object, x86-64 Linux: what is left of
 * the work of GCC's crtbegin.o (Itanium C++ ABI, 3.3.6).
 *
 * __dso_handle names the image that registers a destructor with __cxa_atexit;
 * its value is its own address (hidden, so a shared object has its own).  When
 * the image is unloaded, __cxa_finalize runs what was registered for it: by an
 * entry in .fini_array, whose functions run from the last to the first, so that
 * 65534 is behind the functions with no priority of their own.
 *
 * One member of the archive for both: an image that registers nothing refers to
 * no __dso_handle, and has nothing to run.
 */
__attribute__((visibility("hidden"))) void *__dso_handle = &__dso_handle;

/* (weak: a static program may be without) */
extern void __cxa_finalize(void *handle) __attribute__((weak));

static void image_finalize(void)
{
    if (__cxa_finalize)
        __cxa_finalize(__dso_handle);
}

__attribute__((section(".fini_array.65534"),
               used)) static void (*finalize_entry)(void) = image_finalize;
