//% skip when=arch:wasm32 why=assumes LP64 (a 64-bit long or pointer): with clang it passes for wasm64 and fails its own checks for wasm32
/* cxx-run-flags: -std=c++20 -w */
/* [expr.add], [impl.clang]: arithmetic on a pointer cast to a type the storage was not declared with, in the initializer of
   a variable of static storage duration */
struct Text {
    void *p, *q;
};
void *storage[6];
const Text &first = reinterpret_cast<Text *>(&storage)[0];
const Text &second = reinterpret_cast<Text *>(&storage)[1];
const Text &third = *(reinterpret_cast<Text *>(storage) + 2);
Text *end = reinterpret_cast<Text *>(&storage) + 3;
char *byte = reinterpret_cast<char *>(&storage) + 5;
Text *before = end - 1;
Text *outside = reinterpret_cast<Text *>(&storage) + 5;
int main()
{
    char *at = reinterpret_cast<char *>(storage);
    return (char *)&first != at || (char *)&second != at + 16 || (char *)&third != at + 32 || (char *)end != at + 48 ||
           byte != at + 5 || before != &third || (char *)outside != at + 80;
}
