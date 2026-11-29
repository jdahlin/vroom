// [dcl.align]/2, [expr.const]/8: an enumerator of an unscoped enumeration is
// an integral constant expression as an alignment.
typedef decltype(sizeof 0) size_t;
enum StorageProperty : size_t { kAlignment = 32, kStorageSize = 16 };
enum Plain { kPlain = 64 };
union Storage {
    void *remote;
    alignas(kAlignment) unsigned char local[kStorageSize];
};
template <int N> struct T {
    enum { align = N };
    alignas(align) char c;
};
alignas(kPlain) char g;
int main() {
    alignas(kPlain) char l = 0;
    if (alignof(Storage) != 32 || sizeof(Storage) != 32)
        return 1;
    if (alignof(T<128>) != 128 || sizeof(T<8>) != 8)
        return 2;
    return (reinterpret_cast<size_t>(&g) | reinterpret_cast<size_t>(&l)) % 64 +
           l;
}
