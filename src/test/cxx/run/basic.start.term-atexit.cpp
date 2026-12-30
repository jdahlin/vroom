/* cxx-run-flags: -std=c++20 -fno-use-cxa-atexit -fno-threadsafe-statics -fshort-enums -fpack-struct=4 */
/* cxx-run-requires: os!=windows */
// [basic.start.term]: static variables, arrays and extended temporaries are
// destroyed in reverse order by atexit's functions too; enumerations
// are as small as their values allow, and no member is aligned to more than 4.
extern "C" int printf(const char*,...);
#ifndef __wasm__
extern "C" int __cxa_atexit(void (*)(void *), void *, void *);
// (the tests' runtime has none; WebAssembly's libc does)
extern "C" int atexit(void (*f)()) { return __cxa_atexit(reinterpret_cast<void (*)(void *)>(f), nullptr, nullptr); }
#endif
struct T{int n; T(int n):n(n){printf("T%d ",n);} T(const T&o):n(o.n){printf("copy%d ",n);} T(T&&o):n(o.n){printf("move%d ",n);} ~T(){printf("~%d ",n);}};
T g(1); const T &r = T(2); T arr[2]={3,4};
inline T &f(){ static T l(5); return l;}
T &h(){ static T l(6); return l;}
T nrvo(){ T t(7); return t;}
T prv(){ return T(8);}
enum E {a,b=200}; enum N {m=-1,k=300}; enum B{z=70000};
struct P{char c; long long l; short s;};
#pragma pack(push,4)
struct Q{char c; long long l;};
#pragma pack(pop)
int main(){ f();f();h();h(); T n=nrvo(); T p=prv(); T q=T(9);
 printf("\nenum %zu %zu %zu pack %zu %zu\n",sizeof(E),sizeof(N),sizeof(B),sizeof(P),sizeof(Q));
#ifdef __cpp_threadsafe_static_init
 printf("safe\n");
#endif
 return 0;}
