/* cxx-run-flags: -std=c++20 */
/* [temp.dep.type]/9.4: a member enumeration of a class template is a
   dependent type, so an assignment to an object of one waits for the
   instantiation; a const member function never instantiated may assign
   (Boost.Date_Time's period_formatter). */
template <class C> struct F {
    enum opts { A, B };
    void set(opts o) const { m = o; }
    void put(opts o) { m = o; }
    opts m;
};

int main()
{
    F<char> f{F<char>::A};
    f.put(F<char>::B);
    if (f.m != F<char>::B)
        return 1;
    return 0;
}
