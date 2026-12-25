/* cxx-run-flags: -std=c++20 -fsema2 */
/* [ext:clang_address_space] address_space(N) is a qualifier of a type: of
   the pointee of a pointer, of an object of static storage duration.  On
   these targets every space is the same memory. */
extern "C" int printf(const char *, ...);
#define SPACE(n) __attribute__((address_space(n)))

struct Point {
    int x, y;
};
struct Named : Point {
    int id;
};

SPACE(1) int number = 4;
SPACE(1) Named named{};
int SPACE(1) * to_number = &number;
int *SPACE(3) held;
SPACE(2) int table[4] = {1, 2, 3, 4};
[[clang::address_space(1)]] int declared = 9;

const char *which(int *) { return "none"; }
const char *which(int SPACE(1) *) { return "one"; }
const char *which(int SPACE(2) *) { return "two"; }
const char *which(const int SPACE(2) *, int) { return "const two"; }
template <class T> const char *deduced(T *) { return "T"; }
template <class T> const char *deduced(T SPACE(2) *) { return "T in two"; }

int sum(const SPACE(2) int *first, int count)
{
    int total = 0;
    for (int i = 0; i < count; i++)
        total += first[i];
    return total;
}

template <class T> struct Space {
    static constexpr int number = -1;
};
template <class T> struct Space<SPACE(1) T> {
    static constexpr int number = 1;
};
template <class T> struct WithoutConst {
    using type = T;
};
template <class T> struct WithoutConst<const T> {
    using type = T;
};

template <class A, class B> constexpr bool same = __is_same(A, B);
static_assert(!same<int SPACE(1), int>);
static_assert(!same<int SPACE(0), int>);
static_assert(same<int SPACE(1), SPACE(1) int>);
static_assert(same<WithoutConst<const SPACE(1) int>::type, SPACE(1) int>);
static_assert(same<__remove_cv(const SPACE(1) int), SPACE(1) int>);
static_assert(!same<__decay(SPACE(1) int), int>);
static_assert(same<decltype(to_number), SPACE(1) int *>);
static_assert(same<decltype(held), int *SPACE(3)>);
static_assert(same<decltype(declared), SPACE(1) int>);
static_assert(Space<SPACE(1) int>::number == 1);
static_assert(Space<int>::number == -1);

int main()
{
    named.x = 3;
    named.id = *to_number + 1;
    SPACE(1) Point *base = &named;
    base->y = 7;
    held = (int *)to_number;
    ++*held;
    auto *kept = to_number;
    static_assert(same<decltype(kept), SPACE(1) int *>);
    int copy = *kept;
    int SPACE(1) &bound = number;
    bound += 10;
    printf("%d %d %d\n", named.x, named.y, named.id);
    printf("%d %d %d\n", copy, number, declared);
    printf("%d\n", sum(table, 4));
    printf("%s, %s, %s, %s\n", which(held), which(to_number), which(table),
           which(table, 0));
    printf("%s, %s\n", deduced(held), deduced(table));
}
