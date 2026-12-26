/* [diff.cpp14.dcl.dcl]/3: before C++17 an exception specification is no part
   of the function type: not of a symbol, a specialization or an overload */
//% flags -std=c++14
void takes(void (*)() noexcept);
void takes(void (*)()) {}
template <class T> int instance()
{
    static int count = 0;
    return ++count;
}
void quiet() noexcept {}
void loud() {}
template <class T> int instance_of(T) { return instance<T>(); }
template <bool B> void depends() noexcept(B) {}
int main()
{
    takes(quiet);
    void (*pointer)() noexcept = quiet;
    pointer();
    static_assert(noexcept(quiet()) && !noexcept(loud()), "");
    static_assert(noexcept(depends<true>()) && !noexcept(depends<false>()), "");
    if (instance_of(quiet) != 1 || instance_of(loud) != 2 ||
        instance_of(&depends<true>) != 3)
        return 1;
    return 0;
}
