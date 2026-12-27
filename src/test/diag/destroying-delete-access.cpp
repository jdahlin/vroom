/* diag-vxx-flags: -std=c++20 */
/* [expr.delete]/10, [class.access]: a destroying operator delete that a
   delete-expression selects is checked for access as another is */
namespace std {
using size_t = decltype(sizeof 0);
struct destroying_delete_t { explicit destroying_delete_t() = default; };
}
class Private {
    int x;
    void operator delete(Private *, std::destroying_delete_t) {}
};
class PrivateSized {
    int x;
    void operator delete(PrivateSized *, std::destroying_delete_t, std::size_t) {}
};
template <class T> concept deletable = requires(T *p) { delete p; };
static_assert(!deletable<Private>);
static_assert(!deletable<PrivateSized>);
void destroy(PrivateSized *p) { delete p; }
