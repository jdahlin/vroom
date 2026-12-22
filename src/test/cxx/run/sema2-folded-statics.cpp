/* cxx-run-flags: -std=c++20 -fsema2 */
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
int main() { return early; }
