/* diag-vxx-flags: -std=c++20 -fsema2 */
/* [class.mem]/6: what of a class waits for the outermost class around it, a
   nested class's in every form of member too; [dcl.fct.default]/3: a type's
   default argument waits for none */
struct O {
    template <class T> struct In {
        T a = sizeof(O);
        void f(int x = later()) noexcept(noexcept(later()));
        friend void ff(In, int = later()) {}
    };
    typedef struct Td {
        int v = later();
        int m(int = later()) { return later(); }
    } Tdx;
    using U = struct {
        int w = later();
    };
    struct {
        int an = later();
    } obj;
    template <class T> friend void frt(T, int = later()) {}
    friend void frd(O, int = later()) noexcept(noexcept(later())) {}
    template <> struct In<char> {
        int z = later();
        int k(int = later()) { return later(); }
    };
    template <class T> struct In<T *> {
        int z = later();
    };
    void au(auto x, int = later()) noexcept(noexcept(later())) {}
    operator int() const noexcept(noexcept(later()));
    O(int, int = later()) noexcept(noexcept(later()));
    static constexpr int later() { return 7; }
};
struct Bad {
    using F = void(int = zz());
    void g(void (*)(int = zz()));
    struct In {
        int a = zy();
        void h(int = zy()) noexcept(noexcept(zy()));
    };
    static int zz();
};
struct AfterBad {
    struct In {
        int a = later();
    };
    static int later();
};
struct Guided {
    template <class T> struct B {
        B(T, int);
    };
    B(int, int = later) -> B<int>;
    B(char, int = nowhere) -> B<char>;
    static constexpr int later = 3;
};
