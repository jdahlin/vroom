/* cxx-unsupported: lowering */
/* diag-vpp-flags: -fexceptions */
/* [ext:gnu_asm_statements] an "unwind" clobber with exceptions: the asm
   may throw, and has no unwind edge, so a live object would not be
   destroyed. */
struct T {
    ~T();
};
void f()
{
    T t;
    asm volatile("" ::: "unwind");
}
