// [dcl.align]/6: an alignment-specifier on a class's forward declaration;
// the definition specifies the same (clang's NamespaceAndPrefixStorage).
struct alignas(8) Storage;
struct User {
    Storage *p;
};
struct alignas(8) Storage {
    char c;
};
int main() { return alignof(Storage) == 8 && sizeof(Storage) == 8 ? 0 : 1; }
