// [temp.deduct]/8: an array bound that is invalid with the template arguments
// makes deduction fail, in a parameter's type too
#define check(e)                                                               \
    do {                                                                       \
        if (!(e))                                                              \
            __builtin_abort();                                                 \
    } while (0)

struct None {
};
struct Sized {
    static constexpr int size = 2;
    using type = int;
    int x;
};

template <class T> int of_member(char (*)[sizeof(T().x)])
{
    return 1;
}
template <class T> int of_member(...)
{
    return 2;
}
template <class T> int of_value(int (&)[T::size])
{
    return 1;
}
template <class T> int of_value(...)
{
    return 2;
}
template <class T> int of_type(T, char (*)[sizeof(typename T::type)] = nullptr)
{
    return 1;
}
int of_type(...)
{
    return 2;
}

int main()
{
    int two[2] = {};
    check(of_member<Sized>(nullptr) == 1 && of_member<None>(nullptr) == 2);
    check(of_value<Sized>(two) == 1 && of_value<None>(two) == 2);
    check(of_type(Sized{}) == 1 && of_type(None{}) == 2);
    return 0;
}
