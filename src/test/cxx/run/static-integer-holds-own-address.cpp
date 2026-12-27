/* cxx-run-flags: -std=c++20 -w */
/* vtest-expect exit=0
   [basic.start.static]/3, [impl.clang]: an integer of static storage duration
   initialized with an address is data, also its own address (a unique number
   for a type, as Chromium's node types are) or that of an object that holds
   this one's */
typedef __UINTPTR_TYPE__ Number;

const Number own = reinterpret_cast<Number>(&own);
namespace
{
const Number hidden = reinterpret_cast<Number>(&hidden);
}
Number written = reinterpret_cast<Number>(&written);

extern const Number second;
const Number first = reinterpret_cast<Number>(&second);
const Number second = reinterpret_cast<Number>(&first);

struct Node {
    static const Number type;
};
const Number Node::type = reinterpret_cast<Number>(&Node::type);

template <class T> struct Kind {
    static const Number type;
};
template <class T>
const Number Kind<T>::type = reinterpret_cast<Number>(&Kind::type);

struct Pair {
    Number self;
    int number;
};
extern const Pair pair;
const Pair pair = {reinterpret_cast<Number>(&pair), 7};

template <class T> bool holds(const Number &number, const T &object)
{
    return number == reinterpret_cast<Number>(&object);
}

int main()
{
    static const Number local = reinterpret_cast<Number>(&local);
    if (!holds(own, own) || !holds(hidden, hidden))
        return 1;
    if (!holds(written, written))
        return 2;
    if (!holds(first, second) || !holds(second, first))
        return 3;
    if (!holds(Node::type, Node::type))
        return 4;
    if (!holds(Kind<int>::type, Kind<int>::type) ||
        Kind<int>::type == Kind<char>::type)
        return 5;
    if (!holds(pair.self, pair) || pair.number != 7)
        return 6;
    if (!holds(local, local))
        return 7;
    return 0;
}
