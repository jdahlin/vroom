//% skip when=os:emscripten why=inline assembly of x86-64 and arm64
/* cxx-run-flags: -std=c++20 -w -fsanitize=array-bounds,return -fsanitize-trap=array-bounds,return */
/* vtest-expect exit=0
   [ext:clang_array_bounds]: an index outside an array of known bound traps;
   the bound itself is an index only where no element is accessed, also of an
   array of arrays (the end of its last row, a row's distance from another).
   Each form is called with -1 and up, and `from` is the first index that
   traps */
#include <setjmp.h>

typedef int Four __attribute__((vector_size(16)));
struct Point {
    int x, y;
};
struct Members {
    int inner[3];
    int last[3];
};
int a[10], m[3][5];
Point points[3];
char text[] = "abc";
int total;

int load(int i) { return a[i]; }
int swapped(int i) { return i[a]; }
int store(int i) { return a[i] = 1; }
int compound(int i) { return a[i] += 1; }
int unsigned_index(int i) { return a[static_cast<unsigned>(i)]; }
int inner(int i) { return m[0][i]; }
int outer(int i) { return m[i][0]; }
int member(int i) { return points[i].x; }
int inside(int i) { return Members{}.inner[i]; }
int through(int i)
{
    int(&r)[10] = a;
    return r[i];
}
int four = 4;
int variable(int i)
{
    int v[four];
    return (v[i] = 1);
}
int lane(int i)
{
    Four v = {1, 2, 3, 4};
    return v[i];
}
int address(int i) { return &a[i] != nullptr; }
int bound(int i)
{
    int &r = a[i];
    return &r != nullptr;
}
int plus(int i) { return a + i != nullptr; }
int minus(int i) { return a - -i != nullptr; }
int copy(int i)
{
    Point p = points[i];
    return p.x;
}
int row(int i)
{
    int *end = m[i];
    return end != nullptr;
}
int rows_apart(int i) { return m[i] - m[0] != -1; }
int row_plus(int i) { return m[i] + 0 != nullptr; }
int row_element(int i) { return &m[i][0] != nullptr; }
/* elements that are not held in a register, or not read by one load */
struct Room {
    __int128 wide[3], after[9];
};
Room rooms;
long double extended[12];
_Atomic int atomics[12];
Four lanes[12];
int (Point::*functions[12])();
typedef __int128 Wide3[3];
typedef long double Extended3[3];
typedef _Atomic int Atomic3[3];
typedef Four Lanes3[3];
typedef int (Point::*Functions3[3])();
int assigned_class(int i)
{
    points[i] = Point{};
    return 0;
}
int read_wide(int i) { return static_cast<int>(rooms.wide[i]); }
int store_wide(int i)
{
    rooms.wide[i] = 1;
    return 0;
}
int read_extended(int i)
{
    return static_cast<int>(reinterpret_cast<Extended3 &>(extended)[i]);
}
int read_atomic(int i) { return reinterpret_cast<Atomic3 &>(atomics)[i]; }
int read_lane(int i) { return reinterpret_cast<Lanes3 &>(lanes)[i][0]; }
int store_lanes(int i)
{
    reinterpret_cast<Lanes3 &>(lanes)[i] = Four{};
    return 0;
}
int store_function(int i)
{
    reinterpret_cast<Functions3 &>(functions)[i] = nullptr;
    return 0;
}
int after_comma(int i) { return (0, a[i]); }
int through_cast(int i) { return (const int &)a[i]; }
int through_static_cast(int i) { return static_cast<const int &>(a[i]); }
template <int N> int in_template(int i)
{
    int t[N] = {};
    return t[i];
}

/* no check: the last member may have more elements, the bound is unknown,
   the attribute asks for none */
Members spare[4];
int last_member(int i) { return spare[0].last[i]; }
int pointer(int i)
{
    int *p = spare[0].last;
    return p[i];
}
[[clang::no_sanitize("array-bounds")]] int unchecked(int i)
{
    return spare[0].inner[i];
}
__attribute__((no_sanitize("address", "bounds"))) int unchecked_gnu(int i)
{
    return spare[0].inner[i];
}

jmp_buf back;
void trapped(int) { longjmp(back, 1); }

#if defined(_WIN32)
/* the parts of winnt.h's records that are used here */
struct Context {
    char before_rsp[0x98];
    unsigned long long rsp;
    char before_rip[0xf8 - 0xa0];
    unsigned long long rip;
};
struct Exception {
    unsigned code;
};
struct Pointers {
    Exception *exception;
    Context *context;
};
extern "C" __declspec(dllimport) void *
AddVectoredExceptionHandler(unsigned long, long (*)(Pointers *));

/* go on in trapped, on an aligned stack, as if it had been called */
long on_exception(Pointers *p)
{
    if (p->exception->code != 0xc000001d) /* STATUS_ILLEGAL_INSTRUCTION */
        return 0;                         /* EXCEPTION_CONTINUE_SEARCH */
    p->context->rsp = (p->context->rsp & ~15ull) - 8;
    p->context->rip = reinterpret_cast<unsigned long long>(&trapped);
    return -1; /* EXCEPTION_CONTINUE_EXECUTION */
}
void handle_traps() { AddVectoredExceptionHandler(1, on_exception); }

/* longjmp unwinds up to the frame that is the buffer's first word, and only
   restores the registers where that is 0; trapped has no caller to unwind to */
void jump_without_unwinding() { *reinterpret_cast<void **>(&back) = nullptr; }
#elif defined(__APPLE__)
/* (setjmp keeps the signal mask) */
extern "C" void (*signal(int, void (*)(int)))(int);
void handle_traps()
{
    signal(4, trapped); /* SIGILL */
    signal(5, trapped); /* SIGTRAP */
}
void jump_without_unwinding() {}
#else
/* rt_sigaction, which the tests' runtime does not have: `signal` calls
   trapped, not blocked meanwhile (SA_NODEFER), for it does not return */
struct Action {
    void (*handler)(int);
    unsigned long flags;
    void (*restorer)(int);
    unsigned long mask;
};
void handle(long signal)
{
    Action action = {trapped, 0x44000000, trapped, 0};
#if defined(__x86_64__)
    long result = 13;
    register long size __asm__("r10") = 8;
    __asm__ volatile("syscall"
                     : "+a"(result)
                     : "D"(signal), "S"(&action), "d"(0L), "r"(size)
                     : "rcx", "r11", "memory");
#else
    register long x0 __asm__("x0") = signal;
    register Action *x1 __asm__("x1") = &action;
    register long x2 __asm__("x2") = 0;
    register long x3 __asm__("x3") = 8;
    register long x8 __asm__("x8") = 134;
    __asm__ volatile("svc #0"
                     : "+r"(x0)
                     : "r"(x1), "r"(x2), "r"(x3), "r"(x8)
                     : "memory");
#endif
}
void handle_traps()
{
    handle(4); /* SIGILL */
    handle(5); /* SIGTRAP */
}
void jump_without_unwinding() {}
#endif

bool traps(int (*f)(int), int i)
{
    if (setjmp(back))
        return true;
    jump_without_unwinding();
    total += f(i);
    return false;
}

struct Case {
    int (*f)(int);
    int from;
};
Case cases[] = {{load, 10},    {swapped, 10},        {store, 10},
                {compound, 10}, {unsigned_index, 10}, {inner, 5},
                {outer, 3},    {member, 3},          {inside, 3},
                {through, 10}, {variable, 4},        {lane, 4},
                {address, 11}, {bound, 11},          {plus, 11},
                {minus, 11},   {copy, 4},            {in_template<6>, 6},
                {row, 4},      {rows_apart, 4},      {row_plus, 4},
                {row_element, 3}, {assigned_class, 3}, {read_wide, 3},
                {store_wide, 3}, {read_extended, 3}, {read_atomic, 3},
                {read_lane, 3}, {store_lanes, 3},    {store_function, 3},
                {after_comma, 10}, {through_cast, 10}, {through_static_cast, 10}};
int (*no_checks[])(int) = {last_member, pointer, unchecked, unchecked_gnu};

int main()
{
    handle_traps();
    int number = 0;
    for (Case &c : cases) {
        number++;
        if (!traps(c.f, -1))
            return number;
        for (int i = 0; i < 12; i++)
            if (traps(c.f, i) != (i >= c.from))
                return number;
    }
    for (int (*f)(int) : no_checks)
        if (traps(f, 4))
            return 100;
    if (__has_cpp_attribute(clang::no_sanitize) != 1 ||
        __has_cpp_attribute(clang::flag_enum) != 1)
        return 101;
    return 0;
}
