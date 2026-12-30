/* cxx-run-flags: -fexceptions -std=c++14 */
/* cxx-run-requires: os=linux */
/* (Microsoft's ABI ignores the list, and other C++ libraries may lack set_unexpected) */
/* C++14 [except.spec]/2, /9: a function allows as many types as its exception specification lists, and any other
   exception ends in std::unexpected */
template <int> struct Allowed {
    int value;
};
struct Other {
};

#define TEN(t)                                                                 \
    ONE(t##0) ONE(t##1) ONE(t##2) ONE(t##3) ONE(t##4)                          \
    ONE(t##5) ONE(t##6) ONE(t##7) ONE(t##8) ONE(t##9)
#define HUNDRED TEN() TEN(1) TEN(2) TEN(3) TEN(4) TEN(5) TEN(6) TEN(7) TEN(8) TEN(9)

[[gnu::noinline]] void throws(int number)
{
    switch (number) {
#define ONE(n)                                                                 \
    case n:                                                                    \
        throw Allowed<n>{n + 1000};
        HUNDRED
#undef ONE
    }
    throw Other{};
}

struct Last {
};
void allows(int number) throw(
#define ONE(n) Allowed<n>,
    HUNDRED
#undef ONE
    Last)
{
    throws(number);
}

namespace std
{
using unexpected_handler = void (*)();
unexpected_handler set_unexpected(unexpected_handler) noexcept;
} // namespace std

int unexpected_calls;
void replaces()
{
    unexpected_calls++;
    throw Last{};
}

template <int N> bool passes()
{
    try {
        allows(N);
    } catch (const Allowed<N> &e) {
        return e.value == N + 1000;
    }
    return false;
}

int main()
{
    std::set_unexpected(replaces);
#define ONE(n)                                                                 \
    if (!passes<n>())                                                          \
        return 1;
    HUNDRED
#undef ONE
    if (unexpected_calls)
        return 2;
    try {
        allows(100);
    } catch (const Last &) {
        return unexpected_calls - 1;
    }
    return 3;
}
