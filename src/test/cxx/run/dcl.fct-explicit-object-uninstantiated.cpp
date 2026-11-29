/* cxx-run-flags: -std=c++23 */
/* [dcl.fct] (C++23, P0847R7): an explicit object parameter in a template
   parses, so a translation unit that does not instantiate the template
   compiles (libc++'s <variant> and <format>).  A use of such a member is
   still refused. */
template <class T> struct unused {
    T value;
    T get(this unused self)
    {
        return self.value;
    }
    template <class Self> T forwarded(this Self &&self)
    {
        return self.value;
    }
    T plain()
    {
        return value;
    }
};
template <class T> struct other {
    T value;
};
int main()
{
    other<int> o{3};
    return o.value - 3;
}
