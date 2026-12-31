//% flags --target=x86_64-linux-gnu
/* the convention is part of the type, and a musttail call needs the caller's own */
#define NONE __attribute__((preserve_none))
NONE long none(long);
long (*wrong)(long) = none;
NONE long (*right)(long) = none;
long f(long a) { __attribute__((musttail)) return none(a); }
NONE long g(long a) { __attribute__((musttail)) return right(a); }
NONE int not_a_function;
