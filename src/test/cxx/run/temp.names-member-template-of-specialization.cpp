/* [temp.names]/3: whether the < after R<...>::value begins arguments is for the
   members of the explicit specialization named to say ([temp.expl.spec]/7),
   not for the primary template's */
template <typename Type> struct R {
    static constexpr int value = 3;
};
template <> struct R<char> {
    template <int I> static constexpr int value = I;
};

template <int N> struct K {
    static constexpr int v = N;
};

static_assert(K<R<char>::value<7>>::v == 7);
/* the primary template's is the operator's operand */
static_assert(K<R<int>::value<7>::v == 1);
static_assert(K<R<int>::value<2>::v == 0);

K<R<char>::value<5>> k;
K<R<int>::value<5> m;

int main()
{
    return k.v == 5 && m.v == 1 ? 0 : 1;
}
