/* [over.match.funcs]/4: a member template a using-declaration brings in is the derived class's, so its constraints decide */
/* cxx-run-flags: -std=c++20 */
template <class T> concept IsEmpty = __is_empty(T);
struct Empty {};
struct base { template <IsEmpty T> int foo() { return 0; } template <IsEmpty T> int bar(T) { return 0; } };
struct derived : base {
    using base::foo;
    using base::bar;
    template <class T> int foo() { return 1; }
    template <class T> int bar(T) { return 1; }
};
int main()
{
    derived d;
    return d.foo<Empty>() + d.bar(Empty()) || d.foo<int>() + d.bar(1) != 2;
}
