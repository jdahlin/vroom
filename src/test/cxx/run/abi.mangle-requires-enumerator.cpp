// [abi:mangling.literal]: an enumerator qualified by its enumeration in a
// requires-clause (base::strict_cast).
enum class Rep { kNot, kContained };
template <class D, class S>
inline constexpr Rep kRel = sizeof(S) <= sizeof(D) ? Rep::kContained : Rep::kNot;
template <class T> struct Under { using type = T; };
template <class T> using UnderlyingType = typename Under<T>::type;
template <class Dst, class Src, class SrcType = UnderlyingType<Src>>
    requires(kRel<Dst, SrcType> == Rep::kContained)
constexpr Dst strict(Src value) { return static_cast<Dst>(static_cast<SrcType>(value)); }
template <class T> requires(Rep::kContained != Rep::kNot) int e(T v) { return v; }
int main() { return strict<long>(2) + e(1) - 3; }
