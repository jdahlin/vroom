/* cxx-run-flags: -std=c++20 */
/* [dcl.constexpr]/6, [class.compare.default]/3: a constexpr static member
   function that compares its argument, by the defaulted friend == of a class
   template's specialization, to a constexpr static member, before reading a
   variable that is no constant, has an invocation that is a constant
   expression (V8's MainAllocator::ComputeBlackAllocation, StrongAlias). */
template <class Tag, class U> struct Alias {
    constexpr explicit Alias(const U &v) : value_(v) {}
    friend bool operator==(const Alias &, const Alias &) = default;
    U value_;
};
extern bool flag;
bool flag = false;

struct A {
    using Gen = Alias<struct GenTag, bool>;
    static constexpr Gen kNew{true};
    static constexpr int Compute(Gen g)
    {
        if (g == kNew)
            return 1;
        if (flag)
            return 2;
        return 3;
    }
};


int main()
{
    return A::Compute(A::Gen{false}) == 3 ? 0 : 1;
}
