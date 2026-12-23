/* cxx-run-flags: -std=c++20 -fsema2 */
/* [temp.dep.expr]/3: in a member of the current instantiation, a range-for
   over an object of it whose begin() returns a specialization with the
   class among its arguments is type-dependent */
template <class J> struct IsConst {
    static constexpr bool value = false;
};
template <class J> struct IsConst<const J> {
    static constexpr bool value = true;
};
template <class J> struct Unqualified {
    using type = J;
};
template <class J> struct Unqualified<const J> {
    using type = J;
};
template <bool B, class A, class C> struct Choose {
    using type = A;
};
template <class A, class C> struct Choose<false, A, C> {
    using type = C;
};
template <class A, class B> struct IsSame {
    static constexpr bool value = false;
};
template <class A> struct IsSame<A, A> {
    static constexpr bool value = true;
};
template <bool B> struct Enable {
};
template <> struct Enable<true> {
    using type = int *;
};
template <class J> struct It {
    using other = It<typename Choose<IsConst<J>::value, typename Unqualified<J>::type,
                            const J>::type>;
    int i;
    const int &operator*() const { return i; }
    It &operator++() { ++i; return *this; }
    template <typename I, typename Enable<IsSame<I, It>::value ||
                              IsSame<I, other>::value>::type = nullptr>
    bool operator==(const I &o) const { return i == o.i; }
    template <typename I, typename Enable<IsSame<I, It>::value ||
                              IsSame<I, other>::value>::type = nullptr>
    bool operator!=(const I &o) const { return !operator==(o); }
};
template <class T> struct Json {
    It<const Json> begin() const { return {0}; }
    It<const Json> end() const { return {3}; }
    static int sum(const Json &p) { int s = 0; for (const auto &v : p) s += v; return s; }
    int self() const { int s = 0; for (auto v : *this) s += v; return s; }
};
int main() { Json<int> j; return Json<int>::sum(j) + j.self() - 6; }
