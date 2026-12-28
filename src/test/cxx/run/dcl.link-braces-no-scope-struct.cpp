//% skip when=os:emscripten why=WebAssembly has no _Float16 or __bf16 (clang refuses them)
/* [dcl.link]: a linkage-specification's braces are no scope: struct
   timeval_like, defined in them, is complete outside (glibc's
   <bits/timex.h> has a member `struct timeval time;`). */
extern "C" {
typedef _Float16 half_t;
struct timeval_like {
    long sec;
    long usec;
};
}
struct holder {
    struct timeval_like time;
};
long f(holder &h)
{
    return h.time.sec + h.time.usec;
}
int main()
{
    holder h;
    h.time.sec = 40;
    h.time.usec = 2;
    if (f(h) != 42)
        return 1;
    if (sizeof(half_t) != 2)
        return 2;
    return 0;
}
