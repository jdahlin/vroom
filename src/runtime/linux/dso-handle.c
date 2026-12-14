/*
 * __dso_handle for x86-64 Linux executables: what GCC's crtbegin.o defines and
 * __cxa_atexit's callers pass.  Its value is its own address (hidden, so a
 * shared object has its own), as crtbeginS.o writes it.
 */
__attribute__((visibility("hidden"))) void *__dso_handle = &__dso_handle;
