/* diag-vxx-flags: -std=c++20 -fsema2 */
/* sema2: [class.compare.default]/1, [class.virtual]: a comparison defaulted
   in its class but declared before it, and the operator== a defaulted
   operator<=> declares, on clang's lines */
struct Before;
bool operator==(const Before &, const Before &);
struct Before {
    int a;
    friend bool operator==(const Before &, const Before &) = default;
};

namespace std {
struct strong_ordering {
    int n;
    constexpr operator int() const { return n; }
    static const strong_ordering less, equal, greater;
};
constexpr strong_ordering strong_ordering::less{-1};
constexpr strong_ordering strong_ordering::equal{0};
constexpr strong_ordering strong_ordering::greater{1};
}

struct Derived;
struct Base {
    virtual std::strong_ordering operator<=>(const Derived &) const = 0;
};
struct Derived : Base {
    std::strong_ordering operator<=>(const Derived &) const override = default;
};
