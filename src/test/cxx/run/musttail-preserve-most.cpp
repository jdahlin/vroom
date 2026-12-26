/* cxx-run-requires: os!=windows */
/* (a musttail call with a class in memory is refused there) */
/* [ext:gnu_attributes] musttail between preserve_most functions that pass
   their parameters on unchanged (V8's wasm LEB decoder); on x86-64 the
   restored argument registers are the callee's arguments */
extern "C" int printf(const char *, ...);
struct Empty {};
struct P { unsigned long a; unsigned b; };
struct D {
    long base;
    template <int W>
    __attribute__((noinline, preserve_most)) P read(const unsigned char *pc, Empty name) {
        if (pc[0] + base > W) { return {pc[0] + (unsigned long)base, W}; }
        if constexpr (W < 8) { __attribute__((musttail)) return read<8>(pc, name); }
        else { __attribute__((musttail)) return slow(pc, name); }
    }
    __attribute__((noinline, preserve_most)) P slow(const unsigned char *pc, Empty) { return {pc[0] * 2ul, 99}; }
};
int main() {
    D d{1};
    unsigned char v[] = {2, 5, 100};
    for (int i = 0; i < 3; i++) { P p = d.read<4>(v + i, {}); printf("%lu %u\n", p.a, p.b); }
}
