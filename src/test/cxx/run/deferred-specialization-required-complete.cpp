//% skip when=arch:wasm32 why=assumes LP64 (a 64-bit long or pointer): with clang it passes for wasm64 and fails its own checks for wasm32
/* [temp.inst]/2: a specialization deferred while its argument is being
   defined (up<region> in a member of region) is defined where it must be
   complete (llvm's SmallVector<std::unique_ptr<Region>>, whose default
   size takes sizeof(T)) */
template <class T> struct up { T *p = nullptr; ~up() { delete p; } };
template <class T> struct calc { static constexpr unsigned n = sizeof(T) <= 256 ? 64 / sizeof(T) : 1; };
template <class T, unsigned N = calc<T>::n> struct vec { T items[N]; unsigned size() const { return N; } };
struct region {
  int id;
  static vec<up<region>> make();
};
vec<up<region>> region::make() { return {}; }
int main() { return region::make().size() == 8 ? 0 : 1; }
