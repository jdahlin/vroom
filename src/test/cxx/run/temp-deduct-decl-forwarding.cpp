/* [temp.deduct.decl]/1, [temp.deduct.type]/4 example: the explicit
   specializations f(int&) and f(int&&) of template<class T> f(T&&) are
   f<int&> and f<int>; a call picks each. */
template <class T> int f(T &&) { return 0; }
template <> int f(int &) { return 1; }
template <> int f(int &&) { return 2; }
int main()
{
    int i = 0;
    if (f(i) != 1)
        return 1;
    if (f(0) != 2)
        return 2;
    return 0;
}
