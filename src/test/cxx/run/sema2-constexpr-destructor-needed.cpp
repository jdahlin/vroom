/* cxx-run-flags: -std=c++20 -fsema2 */
/* [temp.inst]/4: a constexpr destructor of a class template's
   specialization is defined when it is needed, not with the class, and
   constant evaluation finds it */
template <class T> struct Pair {
    T *begin;
    T *end;
    constexpr Pair() : begin(nullptr), end(nullptr) {}
    constexpr ~Pair() { (void)(end - begin); }
};
/* the class is instantiated, the destructor's body never may be */
struct Holder {
    struct Never;
    Pair<Never> pair;
    Holder();
    ~Holder();
};

template <class T> struct Add {
    int *total;
    constexpr Add(int *to) : total(to) {}
    constexpr ~Add() { *total += static_cast<int>(sizeof(T)); }
};
constexpr int variable()
{
    int n = 0;
    {
        Add<char> one(&n);
    }
    return n;
}
static_assert(variable() == 1);

struct Wraps {
    Add<short> add;
};
constexpr int member()
{
    int n = 0;
    {
        Wraps wraps{{&n}};
    }
    return n;
}
static_assert(member() == 2);

constexpr int deleted()
{
    int n = 0;
    delete new Add<int>(&n);
    return n;
}
constexpr int from_delete = deleted();

constexpr int temporary()
{
    int n = 0;
    Add<long long>{&n};
    return n;
}
static_assert(temporary() == 8);

constexpr int array()
{
    int n = 0;
    {
        Add<char[3]> both[2] = {{&n}, {&n}};
    }
    return n;
}
static_assert(array() == 6);

template <class T> struct Checked {
    T value;
    constexpr ~Checked() { value = T(); }
};
constexpr Checked<int> global{5};
static_assert(global.value == 5);

template <int N> constexpr int in_template()
{
    int n = 0;
    {
        Add<char[N]> one(&n);
    }
    return n;
}
static_assert(in_template<5>() == 5);

int main()
{
    int n = 0;
    {
        Add<char[7]> at_run_time(&n);
    }
    __builtin_printf("%d %d %d %d %d\n", variable(), member(), from_delete,
                     global.value, n);
}
