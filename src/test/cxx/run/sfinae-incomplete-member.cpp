// [temp.deduct]/8, [temp.spec.partial.match]: T::flag of a class that is only
// declared is a deduction failure, so the primary template is used
// (BoringSSL's DeleterImpl)
extern "C" int printf(const char *, ...);
template <bool B> struct enable {};
template <> struct enable<true> {
    using type = void;
};
template <typename T, typename Enable = void> struct impl {
    static constexpr int value = 1;
};
template <typename T>
struct impl<T, typename enable<T::flag>::type> {
    static constexpr int value = 2;
};
struct opaque;
struct marked {
    static constexpr bool flag = true;
};
struct deleter {
    template <typename T> int operator()(T *) { return impl<T>::value; }
};
int main()
{
    marked m;
    deleter d;
    int a = d(static_cast<opaque *>(nullptr));
    int b = d(&m);
    printf("%d %d\n", a, b);
    return a != 1 || b != 2;
}
