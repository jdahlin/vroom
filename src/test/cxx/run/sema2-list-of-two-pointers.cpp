/* cxx-run-flags: -fsema2 */
/* [support.initlist]: a std::initializer_list that is two pointers, as
   Microsoft's library has it, and [over.built]'s candidates of vectors and
   atomic objects for operands of class type */
extern "C" int printf(const char *, ...);
namespace std
{
template <class T> class initializer_list
{
    const T *first;
    const T *last;

  public:
    constexpr const T *begin() const { return first; }
    constexpr const T *end() const { return last; }
};
} // namespace std

struct Sum {
    int total = 0;
    constexpr Sum(std::initializer_list<int> values)
    {
        for (int value : values)
            total += value;
    }
};
constexpr Sum known{1, 2, 3};
static_assert(known.total == 6);
constexpr std::initializer_list<int> none = {};
static_assert(none.begin() == none.end());

typedef int Four __attribute__((vector_size(16)));
struct ToVector {
    operator Four() const { return Four{1, 2, 3, 4}; }
};
struct ToInt {
    operator int() const { return 5; }
};

template <class T> struct Mixed {
    template <int> constexpr int f() { return 1; }
    template <> consteval int f<1>() { return 2; }
};
static_assert(Mixed<int>().f<1>() == 2 && Mixed<int>().f<0>() == 1);

int main()
{
    int seven = 7;
    Sum made{seven, 8, 9};
    auto list = {seven, 1};
    printf("%d %d %d\n", made.total, int(list.end() - list.begin()),
           list.begin()[1]);
    ToVector v;
    Four sum = v + v;
    sum += v;
    Four same = v == sum;
    printf("%d %d %d\n", sum[0], sum[3], same[0]);
    _Atomic(int) counter = 2;
    ToInt five;
    counter += five;
    counter |= five;
    printf("%d %d\n", int(counter), counter == five);
}
