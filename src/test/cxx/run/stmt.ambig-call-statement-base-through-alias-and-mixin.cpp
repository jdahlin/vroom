/* [stmt.ambig], [class.member.lookup]: `Require(reg);` in a member function
   of a class whose base is a class template specialization (reached through
   an alias template) whose own base is a template parameter: the name is
   found in that parameter's class, so it is a call and no declaration of reg
   (V8's maglev NodeBase::RequireSpecificTemporary in FixedInputValueNodeT
   classes). */
struct NodeBase {
    int required = 0;
    void Require(int reg) { required += reg; }
};
template <class B, class D> struct Mixin : B {};
template <int N, class B, class D> struct Fixed : Mixin<B, D> {};
template <int N, class D> using FixedNode = Fixed<N, NodeBase, D>;

struct Slice : FixedNode<3, Slice> {
    int run(int base);
};

int Slice::run(int base)
{
    auto use_index = [&](int input, int reg) {
        if (input == 0) {
            Require(reg);
        } else {
            Require(reg + 10);
        }
    };
    use_index(0, base);
    use_index(1, base);
    return required;
}

int main()
{
    Slice s;
    return s.run(2) == 14 ? 0 : 1;
}
