/* [expr.call]/14: a call whose result type is an rvalue reference to function
   type is an lvalue: a non-const lvalue reference binds to it
   (Boost.TypeTraits' is_constructible<int (&)(int), int(int)>) */
typedef int Function(int);

int twice(int value)
{
    return 2 * value;
}
Function &&named()
{
    return static_cast<Function &&>(twice);
}
template <class T> T &&passed(T &given)
{
    return static_cast<T &&>(given);
}
template <class T> T &&declared();

template <class From, class To> struct is_same {
    static constexpr bool value = false;
};
template <class T> struct is_same<T, T> {
    static constexpr bool value = true;
};

int by_reference(Function &function)
{
    return function(3);
}
int which(Function &&)
{
    return 1;
}
int which(Function &)
{
    return 2;
}

template <class T> char initializes(T);
template <class To, class From,
          class = decltype(initializes<To>(declared<From>()))>
constexpr bool constructible(int)
{
    return true;
}
template <class To, class From> constexpr bool constructible(...)
{
    return false;
}

static_assert(constructible<Function &, Function>(0));
static_assert(constructible<Function &&, Function>(0));
static_assert(constructible<Function *, Function>(0));
static_assert(!constructible<int &, int>(0));
static_assert(__is_constructible(Function &, Function));
static_assert(__is_constructible(Function &, Function &&));
static_assert(is_same<decltype(named()), Function &>::value);
static_assert(is_same<decltype(declared<Function>()), Function &>::value);

int main()
{
    Function &direct = named();
    if (direct(1) != 2 || by_reference(named()) != 6)
        return 1;
    if (by_reference(passed(twice)) != 6)
        return 2;
    return which(named()) != 2;
}
