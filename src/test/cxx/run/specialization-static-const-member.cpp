/* [temp.expl.spec]/1.5: template<> const T C<A>::m = v; for a const static
   data member the class only declares (V8's ParseResultHolder<T>::id) */
extern "C" int printf(const char *, ...);
enum class Id : int { none, int_, long_ };
template <class T>
struct Holder {
    static const Id id;
    int kind() const { return static_cast<int>(id); }
};
template <>
const Id Holder<int>::id = Id::int_;
template <>
const Id Holder<long>::id = Id::long_;
int main()
{
    Holder<int> a;
    Holder<long> b;
    printf("%d %d\n", a.kind(), b.kind());
}
