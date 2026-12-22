/* diag-vxx-flags: -std=c++20 -fsema2 */
/* sema2 recovery (doc/PLAN-sema2-recovery.md): the operands of an operator
   are all analysed */
#define REFUSED ({ typedef float M __attribute__((matrix_type(2, 2))); 1; })

/* both operands, of each operator converted to poison */
void operands(int a)
{
    a = REFUSED + REFUSED;
    a = REFUSED && REFUSED;
    a = (REFUSED, REFUSED);
}
