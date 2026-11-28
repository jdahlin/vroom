// [over.ics.list]/5: the conversion of an initializer list to
// std::initializer_list<X> is the worst conversion of an element to X, so
// that [over.ics.rank] orders such candidates by their elements
// (abseil's compressed_tuple.h).
namespace std {
template <class E> class initializer_list {
    const E *first;
    decltype(sizeof 0) count;

  public:
    constexpr initializer_list() : first(nullptr), count(0) {}
    constexpr const E *begin() const { return first; }
    constexpr decltype(sizeof 0) size() const { return count; }
};
}

struct False {
    constexpr operator bool() const { return false; }
};
struct True {
    constexpr operator bool() const { return true; }
};

int Or(std::initializer_list<False>) { return 1; }
int Or(std::initializer_list<bool>) { return 2; }

template <bool B> struct Constant {
    using type = False;
};
template <> struct Constant<true> {
    using type = True;
};

template <class... Ts> int any_empty()
{
    return Or({typename Constant<__is_empty(Ts)>::type()...});
}

int number(std::initializer_list<int>) { return 1; }
int number(std::initializer_list<long>) { return 2; }
int number(std::initializer_list<double>) { return 3; }

int reference(const std::initializer_list<int> &) { return 1; }
int reference(const std::initializer_list<long> &) { return 2; }

int two(std::initializer_list<long>, int) { return 1; }
int two(std::initializer_list<int>, long) { return 2; }
int two(std::initializer_list<int>, int) { return 3; }

struct Empty {};

int main()
{
    if (Or({False()}) != 1 || Or({False(), False()}) != 1)
        return 1;
    if (Or({True()}) != 2 || Or({False(), True()}) != 2)
        return 2;
    if (any_empty<int, char>() != 1 || any_empty<int>() != 1)
        return 3;
    if (any_empty<int, Empty>() != 2 || any_empty<Empty>() != 2)
        return 4;
    char c = 'a';
    short s = 1;
    if (number({c}) != 1 || number({c, s}) != 1)
        return 5;
    if (number({1L}) != 2 || number({1.0f}) != 3)
        return 6;
    if (reference({c, s}) != 1 || reference({1L}) != 2)
        return 7;
    if (two({c}, 1) != 3)
        return 8;
    return 0;
}
