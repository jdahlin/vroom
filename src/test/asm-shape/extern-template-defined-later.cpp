/* [temp.explicit]/11: the members of a class with an explicit instantiation
 * declaration are another unit's, also those whose definition is seen after
 * it (LLVM's AnalysisManager<Function>, whose hidden copies under
 * -fvisibility-inlines-hidden left opt without a dynamic symbol).
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O0
 * FLAGS: -std=c++20 -fvisibility-inlines-hidden
 * MATCH: _Z3useR5TakenIiERS_IcE: callq\t_ZN5TakenIiE3getEi@PLT\n
 * MATCH: _Z3useR5TakenIiERS_IcE: callq\t_ZN5TakenIiE5countEv@PLT\n
 */
template <class T> struct Taken {
    int get(int);
    int plain(int);
    static int count();
};
extern template struct Taken<int>;
template <class T> inline int Taken<T>::get(int i)
{
    return i + sizeof(T);
}
template <class T> int Taken<T>::plain(int i)
{
    return i - sizeof(T);
}
template <class T> inline int Taken<T>::count()
{
    return sizeof(T);
}
int use(Taken<int> &a, Taken<char> &b)
{
    return a.get(1) + a.plain(1) + a.count() + b.get(2);
}
