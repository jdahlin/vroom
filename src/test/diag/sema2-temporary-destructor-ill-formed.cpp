/* diag-vxx-flags: -std=c++20 -fsema2 */
/* [class.dtor]/15, [class.temporary]: a temporary's destructor is not
   deleted, in an unevaluated operand and where the temporary is converted
   to the member's type or is the member itself */
struct X {
    ~X() = delete;
    operator int() const
    {
        return 1;
    }
};
struct Converted {
    int n = X();
};
struct Parenthesized {
    int n = (X());
};
struct Member {
    X x = X();
};
struct Braced {
    X x = (X{});
};
using Cast = decltype(X());
constexpr bool thrown = noexcept(X());
