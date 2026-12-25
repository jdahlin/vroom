/* cxx-run-flags: -std=c++20 -fsema2 */
/* [class.mem]/6: a specialization made while the class around its template is incomplete has the default arguments analysed at that class's end */
struct Flag {
    bool v;
    explicit constexpr Flag(bool b) : v(b) {}
};
struct Builtins {
    template <class D> struct Descriptor {
        static int create(int a, Flag f = Flag{true}, int b = D::extra)
        {
            return a + f.v + b;
        }
        template <class T> static T scaled(T t, int by = D::extra + 1) { return t * by; }
    };
    struct Add : Descriptor<Add> {
        static const int extra = 2;
        static int own() { return create(10); }
    };
    int call() { return Add::create(1) + Add::scaled(5); }
};
int main()
{
    return !(Builtins().call() == 19 && Builtins::Add::own() == 13);
}
