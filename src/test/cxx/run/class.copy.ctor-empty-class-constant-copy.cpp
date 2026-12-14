/* cxx-run-xfail: x86-64 -O0 symbols differ from clang's (TODO.md: C++ x86-64 -O0 symbol attributes) */
/* cxx-run-xfail-levels: 0 */
// [class.copy.ctor]/14: the copy of an empty class reads nothing, so any
// variable may be the source of a constant copy: a constexpr one
// default-initialized (V8's `constexpr nullrep_t nullrep;` copied into
// static constexpr members of class templates), a variable of no
// constant value, a const one, an extern one.
struct nullrep_t {};
constexpr nullrep_t nullrep;
constexpr bool operator==(nullrep_t, nullrep_t) { return true; }

nullrep_t plain;
const nullrep_t constant;
extern nullrep_t declared;

template <class T, class = void> struct traits {
    static constexpr auto rep = nullrep;
};
struct S {
    static constexpr nullrep_t rep = nullrep;
};

constexpr nullrep_t a = nullrep;
constexpr nullrep_t b = plain;
constexpr nullrep_t c = constant;
constexpr nullrep_t d = declared;
static_assert(traits<int>::rep == nullrep);
static_assert(S::rep == a);

nullrep_t declared;

int main()
{
    nullrep_t local = plain;
    return !(local == c && c == d);
}
