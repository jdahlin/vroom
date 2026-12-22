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

/* [temp.deduct]/8: the failed first operand removes the candidate, and the
   second is not analysed: analysing it would instantiate Explode<int> */
template <class T> struct Explode {
    static_assert(sizeof(T) == 0, "instantiated");
    static constexpr int value = 0;
};

template <class T> auto probe(int) -> decltype(T::missing + Explode<T>::value);
template <class T> int probe(long);

int result = probe<int>(0);
