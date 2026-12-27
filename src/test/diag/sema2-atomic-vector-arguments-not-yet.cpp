/* diag-vxx-flags: -std=c++20  --target=x86_64-linux-gnu */
/* diag-mode: -c */
/* sema2: an _Atomic vector whose place clang decides otherwise than vcc once the argument
   registers run out (8 bytes take 16 of the stack, one in several registers is split) */
typedef float Two __attribute__((vector_size(8)));
typedef double Eight __attribute__((vector_size(64)));
void take(double, _Atomic(Two));
void take_split(double, _Atomic(Eight));
void pass(_Atomic(Two) *two) { take(1, *two); }
void pass(_Atomic(Eight) *eight) { take_split(1, *eight); }
