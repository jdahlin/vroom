/* diag-mode: -c */ /* diag-vxx-flags: -std=c++20 --target=x86_64-linux-gnu */
/* a builtin that is the back end's own code says at the call what it lacks: a target feature, or a constant */
typedef float Wide __attribute__((vector_size(32)));

void rounded(Wide *x)
{
    *x = __builtin_ia32_roundps256(*x, 1);
}

__attribute__((target("avx"))) void blended(Wide *x, Wide *y, int lanes)
{
    *x = __builtin_ia32_blendps256(*x, *y, lanes);
    *x = __builtin_ia32_blendps256(*x, *y, 3);
}
