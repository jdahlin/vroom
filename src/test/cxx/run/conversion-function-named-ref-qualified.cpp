/* cxx-run-flags: -std=c++20 */
/* a conversion function called by its name: of those to the one type, overload resolution takes
   the one whose cv- and ref-qualifiers fit the object (simdjson's simdjson_result) */
struct Plain {
    operator int() && { return 1; }
    operator int() const & { return 2; }
    operator int() volatile & { return 3; }
    int named() const { return operator int(); }
};
struct Derived : Plain {
    int of_base() const { return Plain::operator int(); }
};

template <class T> struct Base {
    T value;
    operator T() && { return value + 10; }
    operator T() const & { return value + 20; }
    int through_this() const { return this->operator T(); }
};
template <class T> struct Result : Base<T> {
    using Rvalue = T;
    using Lvalue = T;
    operator Rvalue() && { return static_cast<Base<T> &&>(*this).operator T(); }
    operator Lvalue() const & { return Base<T>::operator Lvalue(); }
};

int main()
{
    const Derived constant{};
    if (constant.operator int() != 2 || constant.named() != 2 || constant.of_base() != 2)
        return 1;
    if (Derived{}.operator int() != 1)
        return 2;
    volatile Plain unsteady{};
    if (unsteady.operator int() != 3)
        return 3;
    Result<int> result{{1}};
    const Result<int> &lvalue = result;
    int copied = lvalue;
    int moved = static_cast<Result<int> &&>(result);
    if (copied != 21 || moved != 11 || result.through_this() != 21)
        return 4;
    return 0;
}
