/* diag-vxx-flags: -std=c++20 -fsema2 */
/* [ext:gnu_attributes] clang's enable_if and unavailable: calls that find
   every function disabled, conditions that are never constant, addresses
   that are not always enabled, and uses of an unavailable function */
#define IF(...) __attribute__((enable_if(__VA_ARGS__)))

int global;
int one(int n) IF(n == 1, "n is not one");
int never(int) IF(global, "");
int no_message(int n) IF(n);
int bad_message(int n) IF(n, 1);
int variable IF(true, "");

struct S {
    explicit S(int n) IF(n > 0, "not positive");
    void f(int n) const IF(n == 0, "not zero");
    void f(int n) const IF(n == 1, "not one");
};
int same(int n) IF(n + n == 10, "five");
int same(int n) IF(n * 2 == 10, "five");

int left(int) __attribute__((unavailable("use right")));
int left(long);
struct U {
    U(int) __attribute__((unavailable));
};

struct Incomplete;
Incomplete unfinished(int);

void uses(int n, const S &s)
{
    one(1);
    one(2);
    one(n);
    S(0);
    s.f(0);
    s.f(2);
    same(5);
    int (*p)(int) = one;
    auto q = &one;
    left(1L);
    left(1);
    U u(1);
    unfinished(1);
}

void set(int);
void set(char);
auto chosen = reinterpret_cast<void (*)(int)>(set);
auto by_static = static_cast<void (*)(int)>(set);
