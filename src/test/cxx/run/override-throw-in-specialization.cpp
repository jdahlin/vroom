/* cxx-run-flags: -std=c++11 -Wno-deprecated */
/* [except.spec], [class.virtual]/4: an override of a member of a class template specialization whose dynamic
   exception specification is throw() (libstdc++'s codecvt::do_encoding() const throw(), C++11) */
template <class T> struct Base {
    virtual int encoding() const throw() { return 1; }
    virtual ~Base() {}
};
template <class T> struct Derived : Base<T> {
    int encoding() const throw() { return 2; }
};
int main()
{
    Derived<char> d;
    const Base<char> &b = d;
    return b.encoding() == 2 ? 0 : 1;
}
