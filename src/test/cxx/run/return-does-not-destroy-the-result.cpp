/* cxx-run-flags: -std=c++20 */
/* [stmt.return]/2, [class.dtor]: the object a return statement initializes is its caller's: the function that returns it
   needs no destructor of it, here one of a class that is never defined */
template <class T> struct Owner {
    T *held;
    constexpr Owner(decltype(nullptr)) noexcept : held(nullptr) {}
    ~Owner() { static_assert(sizeof(T) > 0); }
};
class Incomplete;
Owner<Incomplete> none()
{
    return nullptr;
}
Owner<Incomplete> braced()
{
    return {nullptr};
}
Owner<Incomplete> chosen(bool b)
{
    return b ? nullptr : nullptr;
}
template <class T> Owner<T> made()
{
    return nullptr;
}
auto closure = []() -> Owner<Incomplete> { return nullptr; };
Owner<Incomplete> (*address)() = &made<Incomplete>;
int main()
{
    return address != &made<Incomplete>;
}
