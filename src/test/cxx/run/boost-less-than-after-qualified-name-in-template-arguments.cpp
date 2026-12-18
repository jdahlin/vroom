// A '<' after a qualified variable or a dependent member in template
// arguments is the operator (boost/spirit/home/classic/phoenix/operators.hpp):
// ic< S::value < 3, ...> and ic< rank<T>::value < rank<U>::value, ...>.
template <bool B, class T, class E> struct ic { typedef T type; };
template <class T> struct rank { static const int value = 1; };
template <> struct rank<long> { static const int value = 2; };
struct S { static const int value = 1; };

template <typename T0, typename T1>
struct higher_rank {
    typedef typename ic<rank<T0>::value < rank<T1>::value, T1, T0>::type type;
};

ic<S::value < 3, int, char>::type global_value = 4;

int main()
{
    higher_rank<int, long>::type x = 5;
    if (sizeof(higher_rank<int, long>::type) != sizeof(long))
        return 1;
    if (sizeof(higher_rank<long, int>::type) != sizeof(int))
        return 2;
    return x + global_value == 9 ? 0 : 3;
}
