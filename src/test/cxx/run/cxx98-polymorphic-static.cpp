/* cxx-run-flags: -std=c++98 */
/* Before C++11 there is no constexpr: a static of a class with a virtual
   function is constructed by A::A(), which clang defines, not given its
   table pointer as data. */
struct A {
    virtual ~A() {}
};

A global;

A &local()
{
    static A object;
    return object;
}

int main()
{
    return &local() == &global;
}
