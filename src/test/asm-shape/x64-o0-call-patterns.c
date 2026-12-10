/* -O0: ackermann as clang writes it around its calls: an int compared with 0 in its slot
 * (cmpl $0, -8(%rbp)), a call's int result not sign-extended before it is returned, and a
 * value live across a call kept in a stack slot, not in a callee-saved register that the
 * function then saves and restores.
 *
 * Why: llvm-test-suite Shootout ackermann (1.15 and 1.29 vs clang), methcall, Oscar.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O0
 * TEXT: Ack: \tcmpl\t\$0, -\d+\(%rbp\)
 * NO-TEXT: Ack: %rbx
 * NO-TEXT: Ack: \tmovslq\t%eax, %rax
 */
int Ack(int M, int N)
{
    if (M == 0)
        return N + 1;
    if (N == 0)
        return Ack(M - 1, 1);
    return Ack(M - 1, Ack(M, N - 1));
}
