/* diag-flags: -fdeclspec */
/* __declspec is a keyword in C too: the error is at the alignment */
__declspec(noinline) int f(void) { return 1; }
__declspec(align(32)) int a;
int __declspec(noinline noreturn) g(void);
_Static_assert(__alignof__(a) == 16, "32");
