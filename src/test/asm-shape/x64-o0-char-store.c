/* -O0: a char computed from a loaded char and stored at p + i + k is clang's three
 * instructions after the load: no second movsbq of the loaded char, no sign extension before the
 * byte store, the address k(p,i) in the store.
 *
 * Why: llvm-test-suite Polybench (print_element, every output element: 16 such stores).
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O0
 * TEXT: pe: \tmovsbq\t-\d+\(%rbp\), %rax\n\tandl\t\$15, %eax\n\tleal\t48\(%rax\), %eax\n
 * TEXT: pe: \tmovb\t%al, \(%rcx,%rdx,1\)
 * TEXT: pe: \tmovb\t%al, 1\(%rcx,%rdx,1\)
 * NO-TEXT: pe: \tmovsbq\t%al,
 * NO-TEXT: pe: \tleaq\t
 */
void pe(double el, int pos, char *out)
{
    union {
        double d;
        char b[8];
    } u;
    u.d = el;
    *(out + pos) = (u.b[0] & 0x0F) + '0';
    *(out + pos + 1) = (u.b[1] & 0x0F) + '0';
}
