// [dcl.fct.default], [temp.spec.partial.match]: a default argument whose
// conversion matches a partial specialization with a function-type pattern
// (llvm::function_ref<void(Function &)> = nullptr in GlobalOpt.cpp) leaves
// the function's own parameters in scope for its body.
struct Value {
    int n;
    int get() { return n; }
};

template <typename T> struct ref;
template <typename R, typename A> struct ref<R(A)> {
    R (*callback)(A) = nullptr;
    ref() = default;
    ref(decltype(nullptr)) {}
    bool empty() const { return !callback; }
};

static bool dead(Value &GV, int &count, ref<void(Value &)> callback = nullptr)
{
    return GV.get() + count != 0 && callback.empty();
}

int main()
{
    Value v{1};
    int n = 2;
    return dead(v, n) ? 0 : 1;
}
