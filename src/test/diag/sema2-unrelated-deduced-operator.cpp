/* diag-vxx-flags: -std=c++20 -fsema2 */
/* [temp.dep.expr]/3: a subscript of *this is the instantiation's, its error
   too (never reported for Unused); clang's messages */
template <class T> struct Table {
    int *operator[](int);
    auto operator()()
    {
        return 1;
    }
    void read()
    {
        char *p = (*this)[0];
    }
};
template struct Table<int>;

template <class T> struct Unused {
    int *member(int);
    void read()
    {
        char *p = member(0);
    }
};
