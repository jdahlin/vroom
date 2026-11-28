/* [expr.reinterpret.cast]/11: a glvalue, an xvalue too, of type T1 can be
   cast to "reference to T2", an lvalue reference as well as an rvalue
   reference (libc++'s __direct_invoke_result_t casts static_cast<int&&>(0)
   to _Args&& with _Args deduced as int&) */
template <class T> T &&cast_xvalue(int &&x) {
    return reinterpret_cast<T &&>(static_cast<int &&>(x));
}
int main() {
    int a = 5;
    int &r = reinterpret_cast<int &>(static_cast<int &&>(a));
    if (&r != &a)
        return 1;
    int &&q = reinterpret_cast<int &&>(static_cast<int &&>(a));
    if (&q != &a)
        return 2;
    int &l = cast_xvalue<int &>(static_cast<int &&>(a));
    if (&l != &a)
        return 3;
    return 0;
}
