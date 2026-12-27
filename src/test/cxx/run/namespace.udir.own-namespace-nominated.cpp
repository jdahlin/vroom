// [basic.lookup.unqual]/1: a qualifier's name is searched for from the scope
// it is written in, whose own namespace is found although using-directives of
// the global namespace make it and another of the name visible there
// (LibreOffice's cppu::detail and com::sun::star::uno::detail)
extern "C" int printf(const char *, ...);

namespace star
{
namespace uno
{
namespace detail
{
struct Other;
}
} // namespace uno
} // namespace star
namespace bridge
{
namespace detail
{
struct Data {
    int n;
};
} // namespace detail
} // namespace bridge
using namespace bridge;
using namespace star::uno;

namespace bridge
{
struct Holder {
    detail::Data data;
};
template <class T> int twice(T t)
{
    detail::Data d = {t};
    return d.n * 2;
}
} // namespace bridge

int main()
{
    Holder h = {{3}};
    printf("%d %d\n", h.data.n, twice(4));
}
