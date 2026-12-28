//% skip when=os:emscripten why=a program without threads has no thread pointer there (no __tls_base)
//% skip when=os:darwin why=TPIDR_EL0 is not the thread's block there, and may be 0
/* cxx-run-requires: os!=windows */
/* (clang has no __builtin_thread_pointer on Windows) */
/* [ext:clang_builtin_functions] __builtin_thread_pointer(): the thread
   pointer, TPIDR_EL0 on arm64 Linux and %fs:0 on x86-64 Linux, as clang's
   llvm.thread.pointer (LLVM's llvm-exegesis BenchmarkRunner.cpp unregisters
   rseq at __builtin_thread_pointer() + __rseq_offset).  The executable's
   own thread-local variables are near it (local-exec TLS) */
extern "C" int printf(const char *, ...);

static __thread int counter = 7;

static long distance(const char *a, const char *b)
{
    long d = a - b;
    if (d < 0)
        d = -d;
    return d;
}

int main()
{
    const char *first = static_cast<const char *>(__builtin_thread_pointer());
    const char *second = static_cast<const char *>(__builtin_thread_pointer());
    counter++;
    const char *tls = reinterpret_cast<const char *>(&counter);
    int near = 0;
    if (distance(tls, first) < 65536)
        near = 1;
    int same = 0;
    if (first == second)
        same = 1;
    int set = 0;
    if (first)
        set = 1;
    printf("%d %d %d %d\n", set, same, near, counter);
    return 0;
}
