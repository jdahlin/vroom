// The name after rank<T>:: is a member variable template of another class, but
// the qualifier depends on T, so without 'template' its < is the operator
// (boost/spirit/home/classic/phoenix/operators.hpp higher_rank).
struct Other {
    template <class T> static constexpr int value = 3;
};
template <bool B, class T, class E> struct ic { typedef T type; };
template <class T> struct rank { static const int value = 1; };
template <> struct rank<long> { static const int value = 2; };

template <typename T0, typename T1>
struct higher_rank {
    typedef typename ic<rank<T0>::value < rank<T1>::value, T1, T0>::type type;
};

int main()
{
    higher_rank<int, long>::type x = 5;
    return sizeof(x) == sizeof(long) && Other::value<int> == 3 ? 0 : 1;
}
