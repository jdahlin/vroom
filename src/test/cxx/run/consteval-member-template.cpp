// [expr.const]/13: a call of an immediate function in one is no immediate
// invocation, and the immediate function, a member template's
// specialization too ([dcl.constexpr]/2), has no code
enum Status { linked, evaluated };

struct Plain {
    template <int M> static consteval bool is() { return M == 1; }
    template <int M> static consteval bool both() { return is<M>(); }
};

template <Status... states> struct InState {
    template <Status... allowed> static consteval bool any()
    {
        return ((states == allowed) || ...);
    }
    static consteval bool plain() { return any<evaluated>(); }
    template <Status... allowed> static consteval bool is_allowed()
    {
        return any<allowed...>();
    }
};

int main()
{
    if constexpr (!Plain::both<1>())
        return 1;
    if constexpr (!InState<linked>::is_allowed<linked>())
        return 2;
    constexpr bool plain = InState<linked>::plain();
    return plain;
}
