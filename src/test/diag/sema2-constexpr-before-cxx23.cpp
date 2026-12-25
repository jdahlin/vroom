/* diag-vxx-flags: -std=c++20 -fsema2 */
/* what a constexpr function may not be before C++23 (P2448R2, P2242R3), on the lines of clang; cxx/run/sema2-constexpr-without-constant-result.cpp has the same in C++23 */
struct N {
    N();
    ~N();
    int v;
};
constexpr int variable()
{
    N n;
    return n.v;
}
constexpr int parameter(N n)
{
    return 1;
}
constexpr N returned()
{
    return N();
}
struct Destroyed {
    N n;
    constexpr ~Destroyed()
    {
    }
};
struct Copied {
    N n;
    constexpr Copied &operator=(const Copied &) = default;
};
struct Compared {
    bool operator==(Compared) const;
};
struct Compares {
    Compared c;
    constexpr bool operator==(const Compares &) const = default;
};
