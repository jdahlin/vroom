/* diag-mode: -c */
//% flags --target=x86_64-linux-gnu -O2 -Wframe-larger-than=1024
/* -Wframe-larger-than=: a C++ function, a member, a specialization */
void use(char *);
struct S {
    void member();
};
void S::member() { char a[4000]; use(a); }
template <class T> __attribute__((noinline)) void specialized(T) { char a[2000]; use(a); }
void small() { char a[100]; use(a); specialized(1); }
