// Member alias template inherited from a dependent base of a class template,
// named through a typedef-name of that class template (without `template`).

struct NodeBase {
    template <typename T, int N>
    struct Field {
        static constexpr int value = N + sizeof(T);
    };
    template <typename T, int N>
    using NextBitField = Field<T, N>;
};

template <typename BaseT>
struct NodeTMixin : BaseT {
    using Base = NodeTMixin;
};

struct Abort : NodeTMixin<NodeBase> {
    using AbortReasonField = Base::NextBitField<int, 4>;
};

int main()
{
    return Abort::AbortReasonField::value == 4 + static_cast<int>(sizeof(int))
               ? 0
               : 1;
}
