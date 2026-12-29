/* diag-mode: -c */
//% flags --target=wasm32-unknown-unknown -O2 -Wframe-larger-than=1024
/* -Wframe-larger-than=: the functions whose frame is over the limit, in the
   order of the source; not one that is inlined everywhere. */
void use(char *);
static inline __attribute__((always_inline)) void inlined(void)
{
    char big[3000];
    use(big);
}
void small(void) { char a[100]; use(a); }
void large(void) { char a[4000]; use(a); }
void takes_inlined(void) { inlined(); }
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wframe-larger-than"
void ignored(void) { char a[5000]; use(a); }
#pragma clang diagnostic pop
int main(void) { char a[6000]; use(a); return 0; }
