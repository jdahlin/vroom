/* diag-vxx-flags: -std=c++20  --target=x86_64-linux-gnu */
/* diag-mode: -c */
/* sema2: a definition with a parameter whose passing is not described yet is
   refused where leaving the parameter out would be wrong */
typedef long double Pair __attribute__((vector_size(32)));
union Mixed {
    Pair vector;
    int word;
};
struct [[clang::trivial_abi]] Owner {
    int *held;
    ~Owner();
};
int unread(Mixed, int) { return 1; }
int counted(Mixed, int last, ...) { return 2; } /* va_start counts them */
int destroyed(Mixed, Owner) { return 3; }       /* it destroys the last */
