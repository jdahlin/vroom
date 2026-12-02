// [temp.class.order], [temp.deduct.type]/9: partial specializations whose
// pack of non-type arguments starts with a constant or a parameter
// (V8's maglev GetResultLocationAndSizeHelper<index, OperandType::kRegOut,
// operands...> beside <index, operand, operands...>)
extern "C" int printf(const char *, ...);

enum class Op : unsigned char { kReg, kRegOut, kRegOutPair };

template <int index, Op... operands> struct H;
template <int index> struct H<index> {
    static int get() { return -1; }
};
template <int index, Op... operands>
struct H<index, Op::kRegOut, operands...> {
    static int get() { return index * 10 + 1; }
};
template <int index, Op... operands>
struct H<index, Op::kRegOutPair, operands...> {
    static int get() { return index * 10 + 2; }
};
template <int index, Op operand, Op... operands>
struct H<index, operand, operands...> {
    static int get() { return H<index + 1, operands...>::get(); }
};
template <Op... operands> int f() { return H<0, operands...>::get(); }

template <int... ops> struct P;
template <int... ops> struct P<1, ops...> {
    static int get() { return 1; }
};
template <int op, int... ops> struct P<op, ops...> {
    static int get() { return 2; }
};

int main()
{
    printf("%d %d %d\n", f<Op::kReg, Op::kRegOut>(), f<Op::kRegOutPair>(),
           f<Op::kReg>());
    printf("%d %d %d\n", P<1, 2>::get(), P<3, 1>::get(), P<1>::get());
}
