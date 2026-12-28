//% skip when=os:emscripten why=inline assembly of x86-64 and arm64
//% skip when=os:darwin why=its assembler names lack Mach-O's underscore
/* cxx-run-flags: -std=c++20 */
// [class.dtor]/12, [abi:vague-vtable]: deleting an object, or defining a virtual function that is not the key function,
// makes no object: the destructor of a member whose class points to an incomplete one is not instantiated
extern "C" int printf(const char *, ...);
template <class T> struct Own { T *p = nullptr; ~Own() { static_assert(sizeof(T) > 0); delete p; } };
struct Store;
struct Layer { ~Layer(); int id = 5; Own<Store> store; };
template <class T> struct Holder { T *p; ~Holder() { delete p; } };
struct Payload { Own<Store> store; ~Payload(); };
struct Wrapped { Payload payload; };
template <class T> void destroy(T &t) { t.~T(); }
void drop(Holder<Layer> *h) { h->~Holder(); }
void end(Wrapped &w) { destroy(w); }
// (another unit defines these, where Store is complete)
asm(".globl _ZN5LayerD1Ev, _ZN7PayloadD1Ev\n_ZN5LayerD1Ev:\n_ZN7PayloadD1Ev:\n ret\n");
struct Box { virtual void key(); virtual int height() { return 3; } Own<Store> store; };
int main() { printf("ok\n"); }
