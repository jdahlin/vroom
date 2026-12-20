/* diag-vxx-flags: -std=c++20 -fsema2 */
/* sema2: [conv]: no standard conversion of these, on clang's lines */
int x;
int *p = &x;
int b1 = p;                    /* [conv.integral]: a pointer is no integer */
long b2 = nullptr;             /* std::nullptr_t to an integer */
bool b3 = nullptr;             /* [conv.bool]: direct-initialization only */
const signed char minus = 200; /* -56 */
int b4[minus];                 /* [dcl.array]/1: negative */
