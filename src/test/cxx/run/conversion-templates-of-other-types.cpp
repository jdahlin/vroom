/* [over.load]/2.3: member function templates "with the same name" all have a ref-qualifier or none
   has; conversion function templates to different types have different names (GoogleMock's Return) */
extern "C" int printf(const char *, ...);
template <class F> struct Once { int made; };
template <class F> struct Many { int made; };
template <class R> struct Return {
    R value;
    template <class U, class... A> operator Once<U(A...)>() && { return {static_cast<int>(value) + 1}; }
    template <class U, class... A> operator Many<U(A...)>() const { return {static_cast<int>(value)}; }
};
struct Plain {
    template <class T> operator T *() & { return nullptr; }
    template <class T> operator Many<T>() const { return {3}; }
    operator int() && { return 4; }
    operator long() const { return 5; }
};
int main()
{
    Return<short> r{7};
    Many<int(char)> many = r;
    Once<int(char, long)> once = static_cast<Return<short> &&>(r);
    Plain p;
    char *null = p;
    const Plain q;
    Many<int> of_plain = q;
    int four = Plain();
    long five = q;
    printf("%d %d %d %d %d %ld\n", many.made, once.made, null == nullptr, of_plain.made, four, five);
}
