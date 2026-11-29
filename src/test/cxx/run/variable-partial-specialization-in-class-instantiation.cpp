/* cxx-run-flags: -std=c++20 */
// [temp.spec.partial.match]/2: a variable template's partial specialization
// is matched against a class first named while another class is instantiated
// in a default template-argument (enable_if_t<is_dur<To>>) whose alias
// template is declared before the variable template (libc++'s duration_cast
// and __is_duration_v).  The specialization's name is looked up from its
// namespace, not from the class being defined: the call is viable.
template <bool B, class T = void> struct enable_if {};
template <class T> struct enable_if<true, T> { typedef T type; };
template <bool B, class T = void> using enable_if_t = typename enable_if<B, T>::type;
namespace lib {
template <long long N, long long D = 1> struct ratio { static constexpr long long num = N; };
template <class R, class P> struct dur;
template <class T> inline const bool is_dur = false;
template <class R, class P> inline const bool is_dur<dur<R, P> > = true;
template <class R, class P = ratio<1> > struct dur {
  using rep = R;
  static constexpr dur min() { return dur(); }
};
template <class To, class R, class P, enable_if_t<is_dur<To>, int> = 0>
constexpr To cast(const dur<R, P>&) { return To(); }
}
namespace N {
using lib::dur;
using lib::cast;
template <class F> struct B {
  using S = dur<short>;
  static constexpr S value = cast<S>(F::clock_dur::min());
};
struct C { using clock_dur = dur<long long, lib::ratio<1, 1000> >; };
B<C> b;
}

int main()
{
    int bad = 0;
    if (!lib::is_dur<lib::dur<short> >) bad |= 1;
    if (lib::is_dur<int>) bad |= 2;
    return bad;
}
