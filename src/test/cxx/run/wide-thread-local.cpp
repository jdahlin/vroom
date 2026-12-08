/* A thread_local static data member constant-initialized with a 128-bit value
   exports its wrapper as any other does (the -O0 symbols are clang's). */
extern "C" int printf(const char *, ...);

struct S {
    static thread_local const unsigned __int128 w =
        static_cast<unsigned __int128>(1) << 100;
};
thread_local const unsigned __int128 S::w;

template <int N> struct T {
    static constexpr thread_local unsigned __int128 w =
        static_cast<unsigned __int128>(N) << 100;
};
template struct T<1>;

int main() { printf("defined\n"); }
