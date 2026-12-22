/* cxx-run-flags: -std=c++20 -fsema2 */
/* [temp.deduct]/7: the declaration of a template parameter pack is
   substituted into though the pack has no element, so an invalid type in it
   fails the deduction */
struct With {
    typedef int type;
};

template <class T, typename T::type...> int chosen(T) { return 1; }
int chosen(...) { return 2; }

template <class T, template <typename T::type> class...> int templates(T)
{
    return 1;
}
int templates(...) { return 2; }

template <class T, class U> long specified(U) { return 2; }
template <class T, typename T::type...> long specified(int) { return 1; }

template <auto...> struct Values {};
template <class T, class U> struct Partial {
    static constexpr int value = 1;
};
template <class T, typename T::type... N> struct Partial<T, Values<N...>> {
    static constexpr int value = 2;
};
static_assert(Partial<int, Values<>>::value == 1);
static_assert(Partial<With, Values<>>::value == 2);

int main()
{
    if (chosen(0) != 2 || chosen(With()) != 1)
        return 1;
    if (templates(0) != 2 || templates(With()) != 1)
        return 2;
    if (specified<int>(0) != 2 || specified<With>(0) != 1)
        return 3;
    return 0;
}
