/* diag-vxx-flags: -std=c++20 -fsema2 */
/* sema2 recovery (doc/PLAN-sema2-recovery.md): the operands of an operator
   are all analysed */
#define REFUSED ({ typedef float M __attribute__((swift_error(2, 2))); 1; })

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

/* SR4: what a refused declaration lost is not reported again */
#define REFUSED_VALUE                                                          \
    ({                                                                         \
        typedef __attribute__((swift_error(2, 2))) float M;                    \
        0;                                                                     \
    })
typedef __attribute__((swift_error(2, 2))) float Matrix;
struct Holds {
    Matrix bad;
};
void lost()
{
    constexpr int k = REFUSED_VALUE;
    int bound[k];
    static_assert(k == 0);
    constexpr int next = k + 1;
    static_assert(next == 1);
    Holds h;
    int size = sizeof(h) + sizeof(Holds);
    int own = nothing_own;
}

static union {
    int kept;
    Matrix gone;
};
int use_members()
{
    return kept + gone[0][0] + nothing_other;
}

/* every bound of an array declarator, and a new-expression's initializer
   after its type */
void bounds()
{
    int a[nothing_outer][nothing_inner];
    auto p = new int[1][nothing_new]{nothing_braced};
}
