// [expr.const]: evaluating a function-pointer non-type template parameter
// defaulted to nullptr in an `if constexpr (fn == nullptr)` condition.

void g() {}

template <void (*fn)() = nullptr> int f()
{
    if constexpr (fn == nullptr)
        return 1;
    return 2;
}

int main() { return (f<>() == 1 && f<&g>() == 2) ? 0 : 1; }
