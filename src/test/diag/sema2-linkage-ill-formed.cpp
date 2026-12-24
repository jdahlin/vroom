/* diag-vxx-flags: -std=c++20 -fsema2 */
/* [basic.stc.dynamic.deallocation]: destroying operator delete's
   parameters; [dcl.stc]/8: mutable's */
namespace std
{
struct destroying_delete_t {
};
} // namespace std
struct A {
    void operator delete(A *, std::destroying_delete_t);
    void operator delete(A *, std::destroying_delete_t, int);
};
struct B : private A {
    using A::operator delete;
};
struct C : B {
    virtual ~C()
    {
    }
};
template <class T> struct Dependent {
    void operator delete(T *);
    void *operator new(typename T::size);
};
struct Members {
    int target;
    mutable int &reference;
    mutable const int constant = 0;
    int Members::qualified;
    auto width : 3;
};
