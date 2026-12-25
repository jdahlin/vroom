/* diag-vxx-flags: -std=c++20 -fsema2 */
/* [class.mem]/6: a nested class's deferred members that are wrong leave the outer class's to be analysed */
struct Outer {
    struct Inner {
        int wrong = missing;
        int bad(int n = absent);
        int good() { return late; }
    };
    int right(int n = late) noexcept(late == 7) { return n; }
    static constexpr int late = 7;
};
static_assert(noexcept(Outer().right()));
int x = Outer().right();
