/* cxx-run-requires: os=emscripten */
// __externref_t, clang's WebAssembly reference to a value of the host's, in
// C++: overloaded, deduced, value-initialized and in functions' types.  Null
// is the only one a program can make by itself.
[[gnu::noinline]] static bool null(__externref_t x)
{
    return __builtin_wasm_ref_is_null_extern(x);
}
[[gnu::noinline]] static int which(int) { return 1; }
[[gnu::noinline]] static int which(__externref_t) { return 2; }
template <class T> [[gnu::noinline]] T same(T x) { return x; }
template <class T> constexpr bool reference = false;
template <> constexpr bool reference<__externref_t> = true;
struct Host {
    int calls = 0;
    [[gnu::noinline]] virtual __externref_t keep(__externref_t x, int n)
    {
        __externref_t kept = x;
        for (int i = 0; i < n; i++) {
            kept = same(kept);
            calls++;
        }
        return kept;
    }
};
[[gnu::noinline]] static __externref_t zero() { return {}; }

int main()
{
    __externref_t a{}, b = __externref_t();
    auto c = zero();
    __externref_t (*volatile pointer)(__externref_t) = same<__externref_t>;
    Host host;
    if (!null(a) || !null(b) || !null(c) || !null(pointer(a)))
        return 1;
    if (which(c) != 2 || which(3) != 1)
        return 2;
    if (!null(host.keep(__builtin_wasm_ref_null_extern(), 3)) || host.calls != 3)
        return 3;
    if (!reference<decltype(c)> || reference<int>)
        return 4;
    return null(host.calls ? a : (__externref_t)b) ? 0 : 5;
}
