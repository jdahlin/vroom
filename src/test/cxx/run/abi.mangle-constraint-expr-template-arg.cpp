// Non-type expression template argument inside a requires-clause's
// template-id ([abi:mangle.template-arg]: X <expression> E).

enum class OpType { Basic, Table };
enum class Op { First, Second };

consteval OpType Type(Op op) {
    return op == Op::First ? OpType::Basic : OpType::Table;
}

template <OpType T>
struct Traits {
    static constexpr bool is_basic = (T != OpType::Table);
};

struct Holder {
    template <Op op>
        requires(Traits<Type(op)>::is_basic)
    static int Get() {
        return 42;
    }

    template <Op op>
        requires(Type(op) == OpType::Table)
    static int Get() {
        return 7;
    }
};

int main() {
    if (Holder::Get<Op::First>() != 42)
        return 1;
    if (Holder::Get<Op::Second>() != 7)
        return 2;
    return 0;
}
