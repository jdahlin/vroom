/* diag-vxx-flags: -std=c++20 -fsema2 */
/* [temp.explicit]/7: a static data member explicitly instantiated is defined,
   here or further on */
template <class T> struct A {
    static int m;
    static int later;
};
template int A<int>::m;
template int A<long>::later;
template <> int A<long>::m = 0;
template <class T> int A<T>::later = 1;
