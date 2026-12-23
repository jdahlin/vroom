/* diag-vxx-flags: -std=c++20 -fsema2 */
/* [temp.dep.expr]/3: a subscript of *this waits for a deduced operator[]
   alone: an unrelated operator of a deduced return type leaves it decided
   in the template; clang's messages */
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
