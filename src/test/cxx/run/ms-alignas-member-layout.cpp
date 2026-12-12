// [dcl.align] alignas on a data member raises the alignment of a class and a union, under the Microsoft layout too
typedef decltype(sizeof 0) size_t;
enum StorageProperty : size_t { kAlignment = 32, kStorageSize = 16 };
union Storage { void *remote; alignas(kAlignment) unsigned char local[kStorageSize]; };
union S2 { void *remote; alignas(32) unsigned char local[16]; };
int main() { return ((alignof(Storage) == 32) | ((sizeof(Storage) == 32) << 1) | ((alignof(S2)==32)<<2) | ((sizeof(S2)==32)<<3)) == 15 ? 0 : 1; }
