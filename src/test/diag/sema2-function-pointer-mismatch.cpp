/* diag-vxx-flags: -std=c++20 -fsema2 */
/* sema2: clang's messages when a function pointer is initialized from a
   function of another type: where the types first differ */
int g(int);
int g2(int, int);
long (*a)(int) = g;
int (*b)(long) = g;
int (*c)(int, int) = g;
int (*d)(int) = &g2;
long (*e)(long) = g;
int (*f)(int, long) = g2;
