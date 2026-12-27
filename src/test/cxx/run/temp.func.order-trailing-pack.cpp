/* [temp.func.order]/3: a trailing function parameter pack stands for the later parameters (Qt's QMetaObject::invokeMethod) */
extern "C" int printf(const char*,...);
template <class T> struct ext { static constexpr unsigned long value = 0; }; template <class T, unsigned long N> struct ext<T[N]> { static constexpr unsigned long value = N; };
template <class T> inline constexpr unsigned long extent_v = ext<T>::value;
template <class... S> struct Ref {
    static constexpr unsigned long helper() noexcept { unsigned long t = 0; int sizes[] = { extent_v<S>... }; for (int n : sizes) t += n; return t; }
    static constexpr int count = sizeof...(S);
    static constexpr unsigned long size = helper();
    static_assert(size < 1000, "big");
    const char *in[count];
    constexpr Ref(const S &...s) noexcept : in{s...} {}
    constexpr void writeTo(unsigned (&offsets)[2 * count], char (&data)[size]) const noexcept { data[0] = in[0][0]; offsets[1] = 4; }
};
template <unsigned... N> constexpr auto f(const char (&...s)[N]) { return Ref(s...); }
int main() { Ref q{"abc", "defgh"}; auto g = f("a", "bc", "d"); printf("%d %d %d\n", (int)q.size, (int)g.size, g.count);
 unsigned o[4]; char d[10]; q.writeTo(o, d); printf("%c%d\n", d[0], o[1]); }
