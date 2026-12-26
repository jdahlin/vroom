/* cxx-run-flags: -std=c++23 -fexceptions -Wno-dangling */
/* [class.temporary]/7: every temporary of a for-range-initializer lives as
   long as the loop, whatever it is bound to; a parameter object is none */
namespace std {
template <class E> class initializer_list {
    const E *first;
    decltype(sizeof 0) count;

  public:
    constexpr initializer_list() noexcept : first(nullptr), count(0) {}
    constexpr const E *begin() const noexcept { return first; }
    constexpr const E *end() const noexcept { return first + count; }
};
} // namespace std
extern "C" int printf(const char *, ...);

struct Loud {
    char name;
    Loud(char c) : name(c) {}
    Loud(const Loud &of) : name(of.name) { printf("copy "); }
    ~Loud() { printf("~%c ", name); }
};
using List = std::initializer_list<Loud>;

struct Range {
    const Loud &loud;
    const Loud *begin() const { return &loud; }
    const Loud *end() const { return &loud + 1; }
};
const List &same(const List &l) { return l; }
Range range(const Loud &l) { return {l}; }
Range by_default(const Loud &l = Loud('d')) { return {l}; }
Range beside(Loud, const Loud &l) { return {l}; }

/* (the arguments of a placement operator new are no temporaries either) */
struct Placed : Range {
    void *operator new(decltype(sizeof 0), void *at, Loud) { return at; }
    void operator delete(void *, void *, Loud) {}
};
/* a goto out of the initializer ends what it leaves */
void left(bool leaves)
{
    for (auto &c :
         beside(Loud('p'), (Loud('g'), ({
                                if (leaves)
                                    goto out;
                                Loud('h');
                            }))))
        printf("%c ", c.name);
out:
    printf("out ");
}

template <class T> void in_template()
{
    for (auto &c : range('x'))
        printf("%c ", c.name);
    printf("|1\n");
    for (auto &c : range(T('x')))
        printf("%c ", c.name);
    printf("|2\n");
}

int returned()
{
    for (auto &c : range('x'))
        return printf("%c ", c.name);
    return 0;
}

struct Number {
    const int &value;
    constexpr const int *begin() const { return &value; }
    constexpr const int *end() const { return &value + 1; }
};
constexpr Number number(const int &n) { return {n}; }
constexpr int sum()
{
    int total = 0;
    for (int i : number(5))
        total += i;
    for (int i : std::initializer_list<int>({1, 2}))
        total += i;
    return total;
}
static_assert(sum() == 8);

int main(int count, char **)
{
    in_template<Loud>();
    for (auto &c : List({'x', 'y'}))
        printf("%c ", c.name);
    printf("|3\n");
    for (auto &c : same({'x'}))
        printf("%c ", c.name);
    printf("|4\n");
    for (auto &c : Range('x'))
        printf("%c ", c.name);
    printf("|5\n");
    for (auto &c : by_default())
        printf("%c ", c.name);
    printf("|6\n");
    for (auto &c : beside('p', 'x'))
        printf("%c ", c.name);
    printf("|7\n");
    for (auto &c : count > 1 ? range('x') : range('y'))
        printf("%c ", c.name);
    printf("|8\n");
    for (auto &c : (Loud('z'), range('x'))) {
        printf("%c ", c.name);
        break;
    }
    printf("|9\n");
    returned();
    printf("|10\n");
    try {
        for (auto &c : range('x')) {
            printf("%c ", c.name);
            throw 1;
        }
    } catch (int) {
        printf("caught ");
    }
    printf("|11\n");
    left(true);
    printf("|12\n");
    left(false);
    printf("|13\n");
    alignas(Placed) char place[sizeof(Placed)];
    for (auto &c : *new (place, 'p') Placed{{Loud('x')}})
        printf("%c ", c.name);
    printf("|14\n");
}
