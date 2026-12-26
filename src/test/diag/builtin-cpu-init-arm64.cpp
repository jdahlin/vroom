/* diag-vxx-flags: -std=c++20 --target=aarch64-linux-gnu */
/* __builtin_cpu_init and __builtin_cpu_is are x86-64's, as __has_builtin says */
#if __has_builtin(__builtin_cpu_init) || __has_builtin(__builtin_cpu_is)
#error "claimed"
#endif
void init() { __builtin_cpu_init(); }
int is() { return __builtin_cpu_is("intel"); }
