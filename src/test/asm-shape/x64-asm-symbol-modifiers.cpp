/* [ext:gnu_asm_statements]: %P of a memory operand that is a symbol is the symbol alone, so that `call %P0` calls the
 * function and does not load its address from its code; %H is eight bytes further.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O2
 * FLAGS: -std=c++20 -fno-pie
 * MATCH: _Z6callerv: call _Z6calleev\n
 * MATCH: _Z6callerv: # _ZL4data _ZL4data\(%rip\) _ZL4data\+8\(%rip\)\n
 */
extern void callee();
__attribute__((used)) static long data[2];
void caller()
{
    asm("call %P0" ::"m"(callee));
    asm("# %P0 %0 %H0" ::"m"(data));
}
