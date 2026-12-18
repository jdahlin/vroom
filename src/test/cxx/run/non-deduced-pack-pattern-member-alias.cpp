// [temp.deduct.type]/5.1: tuple<value_type_t<N>...> in a function parameter
// deduces nothing; the trailing N... does.
template <class... T> struct Tuple {};
template <class D> using value_type_t = typename D::value_type;
enum class Req { kNo, kYes };
template <class V, Req R, class... D> struct Agg {};
struct IntD { using value_type = int; };
struct CharD { using value_type = char; };

struct Registration {
    template <class... N>
    int with(Agg<Tuple<value_type_t<N>...>, Req::kNo, N...>) &&
    {
        return static_cast<int>(sizeof...(N));
    }
    template <class... N> int with(N &&...) && { return 0; }
};

int main()
{
    int two = Registration{}.with(Agg<Tuple<int, char>, Req::kNo, IntD, CharD>{});
    return two == 2 ? 0 : 1;
}
