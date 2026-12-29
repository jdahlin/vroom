//% skip when=arch:wasm32 why=assumes LP64 (a 64-bit long or pointer): with clang it passes for wasm64 and fails its own checks for wasm32
/* cxx-run-flags: -std=c++20 */
/* [impl.clang]: an object of static storage duration that no constant
   expression initializes is data when its initializer folds: numbers as
   pointers, addresses as integers, offsetof's idiom through a null pointer,
   in aggregates too.  seen() runs before any initializer below it would. */
constexpr int f() { return __builtin_is_constant_evaluated() ? 1 : 2; }
struct S { int member; };
struct Two { int first, second; };
struct N { int w; int *member; };
struct M { int *p; };
struct A { unsigned long long a; };
struct B { int w; int bits : 4; int *p; };
struct F { int w; float x; double y; bool set; int *p; };
extern F fv;
extern F fa[3];
extern int elements[4];
extern int *cast;
extern long long distance;
extern N nb;
extern M m1;
extern A ad;
extern B mixed;
int seen();
int early = seen();
int elements[4];
int seen()
{
    if (cast != reinterpret_cast<int *>(8192))
        return 1;
    if (distance != 6)
        return 2;
    if (nb.w != 2 || nb.member)
        return 3;
    if (m1.p != reinterpret_cast<int *>(8192))
        return 4;
    if (ad.a != reinterpret_cast<unsigned long long>(&elements[2]))
        return 5;
    if (mixed.w != 2 || mixed.bits != 2 ||
        mixed.p != reinterpret_cast<int *>(8192))
        return 6;
    /* (a float beside a part that folds is its own four bytes) */
    if (fv.w != 2 || fv.x != 1.5f || fv.y != 5.0 || !fv.set)
        return 7;
    if (fa[0].x != 3.5f || fa[1].x != 0 || __builtin_signbit(fa[2].x) == 0)
        return 8;
    return 0;
}
int *cast = reinterpret_cast<int *>(4096ull * f());
long long distance =
    reinterpret_cast<char *>(&static_cast<Two *>(nullptr)->second) -
    reinterpret_cast<char *>(static_cast<Two *>(nullptr)) + f();
N nb = {f(), &static_cast<S *>(nullptr)->member};
M m1 = {reinterpret_cast<int *>(8192)};
A ad = {reinterpret_cast<unsigned long long>(&elements[2])};
B mixed = {f(), f(), reinterpret_cast<int *>(4096ull * f())};
F fv = {f(), 1.5f, 2.5 * f(), true, reinterpret_cast<int *>(4096ull * f())};
F fa[3] = {{f(), 3.5f, 0, false, reinterpret_cast<int *>(4096ull * f())},
           {},
           {0, -0.0f}};
int main() { return early; }
