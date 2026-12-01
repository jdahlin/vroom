// [enum.udecl]/2: a using-enum-declaration introduces the enumerators of
// the named enumeration; an empty one introduces none, and one reached
// through a base's typedef of an explicit specialization's member
// enumeration is the same enumeration (V8's regexp BytecodeOperandNames<bc>
// and BytecodeOperands<bc>).

enum class Bytecode { kPush, kHalt };

template <Bytecode bc> struct OperandNames;
template <> struct OperandNames<Bytecode::kPush> {
    enum class Operand { value, width };
    using enum Operand;
};
template <> struct OperandNames<Bytecode::kHalt> {
    enum class Operand {};
    using enum Operand;
};

template <Bytecode bc> struct OperandsBase {
    using Operand = OperandNames<bc>::Operand;
    static constexpr int Index(Operand op) { return static_cast<int>(op); }
};

template <Bytecode bc> class Operands;
template <> class Operands<Bytecode::kPush> final
    : public OperandsBase<Bytecode::kPush> {
  public:
    using enum Operand;
};
template <> class Operands<Bytecode::kHalt> final
    : public OperandsBase<Bytecode::kHalt> {
  public:
    using enum Operand;
};

int main()
{
    if (Operands<Bytecode::kPush>::Index(Operands<Bytecode::kPush>::width) != 1)
        return 1;
    if (OperandNames<Bytecode::kPush>::value !=
        OperandNames<Bytecode::kPush>::Operand::value)
        return 2;
    return 0;
}
