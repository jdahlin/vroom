/* diag-vxx-flags: -std=c++20 -fsema2 -fsyntax-only */
/* [class.mem]/6: a nested class's default member initializers are
   complete-class contexts of the class around it: until that is complete the
   implicit default constructor cannot be used */
struct Outer {
    template <class T> struct Initialized {
        int n = 0;
    };
    static_assert(!__is_constructible(Initialized<int>));
    template <class T> struct Plain {
        int n;
    };
    static_assert(__is_constructible(Plain<int>));
    struct Member {
        int n = 0;
    };
    static_assert(!__is_constructible(Member));
};
static_assert(__is_constructible(Outer::Member));
