// [conv.ptr]/1: no standard conversion makes a pointer of an enumeration
// (only an integer literal 0 or a std::nullptr_t prvalue is a null pointer
// constant): __is_assignable(Node *&, Enum) is false, which selects the
// other partial specialization (V8's GraphAssemblerLabelForXHelper with
// is_assignable<Node*&, BranchHint>).

enum class BranchHint { kNone, kTrue };
struct Node {
    int id;
};

template <bool B, class T = void> struct enable_if {};
template <class T> struct enable_if<true, T> {
    using type = T;
};

template <class T, class Enable, class... Us> struct LabelFor {
    static constexpr int kind = 0;
};
template <class T, class... Us>
struct LabelFor<T, typename enable_if<(__is_assignable(T &, Us) && ...)>::type,
                Us...> {
    static constexpr int kind = sizeof...(Us);
};

int main()
{
    if (LabelFor<Node *, void, Node *, Node *>::kind != 2)
        return 1;
    if (LabelFor<Node *, void, BranchHint>::kind != 0)
        return 2;
    return 0;
}
