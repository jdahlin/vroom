/* cxx-run-flags: -std=c++20 -fsema2 */
// What only the instantiation can decide about the current instantiation: an
// object of it made from another type, its copy returned as a reference
// ([temp.dep.type]), made from a braced list where a base is dependent, and
// passed to a function object with a constrained template
// ([temp.dep.constexpr]).
extern "C" int printf(const char *, ...);
template <class T> struct Storage { using type = unsigned; };
template <class T> concept Counted = requires(T &t) { t.size(); };
struct Size { template <Counted R> constexpr int operator()(R &&r) const { return r.size(); } };
inline constexpr Size size_of{};

template <class E> class Set {
  public:
    using S = typename Storage<E>::type;
    class Iterator {
      public:
        Iterator &operator++() { value &= value - 1; return *this; }
        int operator*() const { return static_cast<int>(value & -value); }
        friend bool operator==(const Iterator &, const Iterator &) = default;
      private:
        Iterator(S v) : value(v) {}
        friend Set;
        S value;
    };
    Set(S s) : bits(s) {}
    Iterator begin() const { return bits; }
    Iterator end() const { return 0; }
    int size() const { int n = 0; for (int v : *this) n += v != 0; return n; }
    int asked() const { return size_of(*this); }
    S bits;
};

template <class T> struct Base { T *at; int step; };
template <class T> struct Walk : Base<T> {
    static Walk of(T *p) { return Walk{{p, 2}}; }
    static Walk plain(T *p) { return {p, 0}; }
    T value() const { return this->at[this->step]; }
};

int main()
{
    Set<int> set(22);
    for (int v : set) printf("%d ", v);
    printf("%d\n", set.asked());
    int values[] = {5, 6, 7};
    printf("%d %d\n", Walk<int>::of(values).value(), Walk<int>::plain(values).value());
}
