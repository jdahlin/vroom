// [temp.inst]/2: a class template specialization named only as a pointer
// parameter's pointee is not instantiated when its argument class is
// completed; an explicit specialization declared after that use defines
// it (LLVM's DenseMapInfo<AffineExpr>, named by a member function of
// AffineExpr before llvm/IR/AffineExpr.h specializes it).
template <typename T> struct Info {
    static_assert(sizeof(T) == 12345, "Info<T> must not be instantiated");
};
template <typename K, typename KI = Info<K>> struct Map {
    K key;
    int size() const { return KI::size(); }
};
struct E {
    int v;
    int g(const Map<E> *map) const;
};
template <> struct Info<E> {
    static int size() { return 7; }
};
int E::g(const Map<E> *map) const { return map->size() + v; }
int main()
{
    Map<E> m{{1}};
    E e{3};
    return e.g(&m) == 10 ? 0 : 1;
}
