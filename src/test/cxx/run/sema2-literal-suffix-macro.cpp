/* cxx-run-flags: -std=c++20 -fsema2 */
/* [lex.ext], [cpp.concat]: a suffix touching a literal is part of it, no
   macro's name; apart from it, the name expands */
using size_t = decltype(sizeof 0);

constexpr int operator""_one(const char *, size_t) { return 10; }
constexpr int operator""_one(char) { return 20; }

#define _one +1
#define CAT(a, b) a##b
#define BODY ("a"_one + 'c'_one)
#define ARGUMENT(x) x
/* (the suffix last in a replacement list) */
#define TAIL "a"_one

int main()
{
    static_assert("a"_one == 10);
    static_assert('c'_one == 20);
    static_assert(CAT("a", _one) == 10);
    static_assert(BODY == 30);
    static_assert(TAIL == 10);
    static_assert(ARGUMENT(ARGUMENT("a"_one)) == 10);
    static_assert(ARGUMENT("a"_one) == 10);
    const char *apart = "ab" _one;
    const char *commented = "ab"/**/_one;
    return *apart != 'b' || *commented != 'b';
}
