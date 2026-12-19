/* cxx-run-flags: -std=c++20 */
// [temp.friend]/1: a friend declaration with a template-id names a specialization; a
// call that selects it needs its definition (boost intrusive_ref_counter).
namespace blk {
template<class D, class C> struct rc;
template<class D, class C> void add_ref(const rc<D, C> *p) noexcept;
template<class D, class C> struct rc {
    int n;
    friend void add_ref<D, C>(const rc<D, C> *p) noexcept;
};
template<class D, class C> inline void add_ref(const rc<D, C> *p) noexcept { ++const_cast<rc<D, C> *>(p)->n; }
}
struct P {};
struct M : blk::rc<M, P> {};
template<class T> void use(T *p) { add_ref(p); }
using namespace blk;
int main() { M m; m.n = 0; use(&m); return m.n == 1 ? 0 : 1; }
