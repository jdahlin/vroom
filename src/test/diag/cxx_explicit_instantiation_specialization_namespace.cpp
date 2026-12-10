/* diag-differs: no note at the specialization */
// [temp.explicit]/5: an explicit instantiation of an explicit specialization
// has no effect, and still names it from an enclosing namespace
namespace N {
template <class T>
int v = 1;
template <>
int v<int> = 2;
}
namespace X {
using N::v;
extern template int v<int>;
}
