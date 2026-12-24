/* cxx-run-flags: -std=c++20 -fsema2 */
/* C11's _Generic, clang's extension in C++: chosen by the operand's type,
   in a template once it is known; and GNU's __auto_type */
template <class T> constexpr int kind(T value)
{
    return _Generic(value, int: 1, double: 2, const char *: 3, default: 4);
}
static_assert(kind(1) == 1 && kind(1.0) == 2 && kind("a") == 3 &&
              kind('a') == 4);
static_assert(_Generic(1L, long: true, default: false));

int calls;
int called()
{
    return ++calls;
}

int main()
{
    /* the operand is not evaluated, nor what is not chosen */
    int chosen = _Generic(called(), int: 5, default: called());
    if (chosen != 5 || calls)
        return 1;
    _Generic(1, int: chosen, default: calls) = 7;
    if (chosen != 7)
        return 2;
    __auto_type copy = chosen;
    copy++;
    if (copy != 8 || chosen != 7)
        return 3;
    return kind(2.0) - 2;
}
