#include <unistd.h>
#include <sys/mman.h>
#include <sys/select.h>
#include <linux/futex.h>
#include <netinet/in.h>
#include <pthread/qos.h>
#  include   <fcntl.h>
#include <vector>
// #include <poll.h>
void f(int x)
{
    int a __attribute__ ((aligned(8)));
    int b __attribute__((unused));
    __declspec(dllexport) int c; __forceinline int d; __cdecl; __stdcall;
    auto m = _MSC_VER + x_MSC_VER;
    __int128 i; __uint128_t j; unsigned __int128 k; __int128_t l; __int128_tx;
    __typeof__(x) t1; __typeof(x) t2; typeof (x) t3; typeofx(x);
    __thread int tl; _Thread_local int tl2;
    __asm__ volatile("nop"); asm volatile ("x"); asm   volatile; __asm int3;
    switch (x) { case 1 ... 5: break; case 6: break; case A ... B : break; case C: x ? y : z; }
    int e = x ?: 3; int g = x ? : 3;
    __extension__ int h; __auto_type z = 1; __label__ L;
#pragma GCC diagnostic ignored "-Wfoo"
#  pragma   clang diagnostic push
#pragma once
#if defined(__linux__) || defined ( __APPLE__ ) || defined( __GNUC__ )
#ifdef __x86_64__
#ifndef __aarch64__
#if !__clang__
#if __linux__foo
#endif
    unsigned long u1; long long u2; long int u3 = 1; unsigned long int u4, u5;
    long (*fp)(void); sizeof(long); sizeof ( unsigned long ); sizeof(long long);
    long v[2];
    printf("%ld %lu %lx %5.3lu", 1);
    int pc = a %lx; int pd = a % l;
    const char *p1 = "/dev/null"; const char *p2 = "/tmp/x"; const char *p3 = "/usr"; const char *p4 = "/usrx/";
    char sep = '/'; if (c == '/') ; foo('/', 1);
    getenv("HOME"); getenv ("USER");
    alloca(10); alloca (3); my_alloca(4);
    struct S { int a[]; char b [ ] ; } s;
    int r1 = __restrict_; int r2 = __restrict__; int r3 = __restrict;
    __builtin_expect(1, 1); __builtin_clzll(3); __builtin_foo(1); __builtin_unreachable ();
    char buf[strlen(x) + 5]; char buf2[n + 1]; char buf3[(n) + 12 ]; char buf4[a[0] + 5];
    fork(); vfork (); execvp(a); epoll_create(1); epoll_(2); my_fork(); sigaction (1);
}
const int tbl[3] = {
    [0] = 1,
  [1]=2,
    [2] == 3,
};
