/* diag-vxx-flags: -std=c++20 -fsema2 */
/* [basic.link], [basic.def.odr]: the used entities only this translation unit
   can define; [basic.stc.dynamic.deallocation]: destroying operator delete's
   parameters; [dcl.stc]/8: mutable's */
typedef struct {
} const NoLinkage1;
auto x = [] {};
typedef decltype(x) NoLinkage2;
extern NoLinkage1 no_linkage1();
extern NoLinkage2 no_linkage2();
inline auto y = [] {};
extern decltype(y) visible();
namespace
{
struct Internal {
};
} // namespace
Internal internal();
Internal unused();
extern inline int not_defined;
extern inline int defined_later;
void uses()
{
    no_linkage1();
    no_linkage2();
    visible();
    internal();
    not_defined = defined_later;
}
inline int defined_later = 1;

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
