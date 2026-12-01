template <class A, int = 0>
[[__nodiscard__]] inline __attribute__((__enable_if__(true, ""))) int fpc(A x) noexcept { return 0; }
int g() { return fpc(1); }
