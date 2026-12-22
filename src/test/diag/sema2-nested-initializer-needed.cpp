/* diag-vxx-flags: -std=c++20 -fsema2 */
/* [class.mem]/6: a nested class's default member initializer is analysed
   when the enclosing class is complete, so what needs it before that, outside
   a complete-class context, is ill-formed (clang's words) */
struct outer {
    struct braced {
        int a = 1;
    };
    static constexpr braced made{};
    struct argument {
        int b = 1;
    };
    void take(argument = argument{});
    struct specified {
        int c = later;
    };
    static_assert(noexcept(specified()));
    static const int later = 1;
};

/* (complete there) */
struct whole {
    struct inner {
        int d = 1;
    };
    inner member = inner{};
    int get() { return inner{}.d; }
};
