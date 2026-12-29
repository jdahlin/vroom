/* [abi:classify]: a _BitInt of more than 128 bits is of class MEMORY: passed
 * on the stack in whole eightbytes, returned through the address in rdi, also
 * in rax.  An integer after it is in the first free register.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O2
 * FLAGS: -std=c++23 -fvir-verify
 * MATCH: _Z4nextDB200_i: leaq\t8\(%rsp\), %rax
 * MATCH: _Z4nextDB200_i: %rdi, %rax\n\tretq
 * MATCH: _Z6secondDB200_i: \tmovl\t%edi, %eax\n
 */
_BitInt(200) next(_BitInt(200) x, int) { return x; }
int second(_BitInt(200), int y) { return y; }
