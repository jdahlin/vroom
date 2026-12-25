/* cxx-run-requires: cpu=x86_64, feature=sse4.2 */
/* [ext:clang_builtin_functions] the SSE4.2 string compares of implicit and
   explicit lengths: the index, the mask and the flags, over several controls */
extern "C" int printf(const char *, ...);
typedef char V16 __attribute__((vector_size(16)));

template <int Control>
__attribute__((noinline, target("sse4.2"))) void run(V16 a, V16 b)
{
    V16 mi = __builtin_ia32_pcmpistrm128(a, b, Control);
    V16 me = __builtin_ia32_pcmpestrm128(a, 4, b, 9, Control);
    printf("%d: %d %d | %d %d %d %d %d | %d %d %d %d %d | %d %d\n", Control,
           __builtin_ia32_pcmpistri128(a, b, Control),
           __builtin_ia32_pcmpestri128(a, 4, b, 9, Control),
           __builtin_ia32_pcmpistria128(a, b, Control),
           __builtin_ia32_pcmpistric128(a, b, Control),
           __builtin_ia32_pcmpistrio128(a, b, Control),
           __builtin_ia32_pcmpistris128(a, b, Control),
           __builtin_ia32_pcmpistriz128(a, b, Control),
           __builtin_ia32_pcmpestria128(a, 4, b, 9, Control),
           __builtin_ia32_pcmpestric128(a, 4, b, 9, Control),
           __builtin_ia32_pcmpestrio128(a, 4, b, 9, Control),
           __builtin_ia32_pcmpestris128(a, 4, b, 9, Control),
           __builtin_ia32_pcmpestriz128(a, 4, b, 9, Control), mi[0] & 0xff,
           me[1] & 0xff);
}

int main()
{
    V16 a = {'a', 'b', 'c', 'd', 0};
    V16 b = {'x', 'a', 'b', 'c', 'd', 'e', 'a', 'b', 'c', 'd', 0};
    run<0x00>(a, b);
    run<0x0c>(a, b);
    run<0x08>(a, b);
    run<0x40>(a, b);
    run<0x44>(a, b);
    run<0x04>(b, a);
    return 0;
}
