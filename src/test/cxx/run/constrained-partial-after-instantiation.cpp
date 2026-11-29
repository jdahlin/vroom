/* cxx-run-flags: -std=c++20 */
// [temp.class.spec.match]/3: a constrained partial specialization declared
// after an instantiation it does not match (its constraints are not
// satisfied) is fine; clang accepts it.
template <class T, class U>
struct pair_traits { static constexpr int value = 1; };

template <class T> concept small = sizeof(T) <= 2;

int early = pair_traits<long, long>::value;

template <class T, class U>
    requires(small<T> && small<U>)
struct pair_traits<T, U> { static constexpr int value = 2; };

int main()
{
    int bad = 0;
    if (early != 1) bad |= 1;
    if (pair_traits<long, long>::value != 1) bad |= 2;
    if (pair_traits<char, short>::value != 2) bad |= 4;
    return bad;
}
