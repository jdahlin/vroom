// [expr.mptr.oper] in constant evaluation: E1.*E2 and E1->*E2 to a data
// member (read and written) and to a member function (called), the member
// pointer a prvalue bound to a forwarding reference (llvm's
// STLForwardCompatTest: constexpr int B = llvm::invoke(&InvokeTest::Value,
// InvokeTest{42}))
/* cxx-run-flags: -std=c++17 */
struct InvokeTest {
    int Value;
    int Other;
    constexpr int scale(int Factor) const { return Value * Factor; }
    constexpr int &getRef() { return Value; }
};

template <class F, class O, class... A>
constexpr int invoke(F &&f, O &&o, A &&...a)
{
    if constexpr (sizeof...(A) == 0)
        return static_cast<O &&>(o).*f;
    else
        return (static_cast<O &&>(o).*f)(static_cast<A &&>(a)...);
}

constexpr int through_pointer(int InvokeTest::*m)
{
    InvokeTest t{1, 2};
    InvokeTest *p = &t;
    p->*m += 10;
    return t.Value * 100 + t.Other;
}

constexpr int call_ref()
{
    InvokeTest t{3, 4};
    int &(InvokeTest::*get)() = &InvokeTest::getRef;
    (t.*get)() = 7;
    return t.Value;
}

static constexpr int B = invoke(&InvokeTest::Value, InvokeTest{42});
static_assert(B == 42, "");
static constexpr int C = invoke(&InvokeTest::scale, InvokeTest{5}, 3);
static_assert(C == 15, "");
static_assert(through_pointer(&InvokeTest::Value) == 1102, "");
static_assert(through_pointer(&InvokeTest::Other) == 112, "");
static_assert(call_ref() == 7, "");

int main()
{
    int sum = B + C + through_pointer(&InvokeTest::Other) + call_ref();
    return sum - 176;
}
