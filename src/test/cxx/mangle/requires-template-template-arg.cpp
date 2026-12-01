// RUN: -std=c++20
namespace absl {
template <typename> class FunctionRef;
}
template <typename, template <typename...> class>
constexpr bool is_inst = false;
template <typename> class FunctionRef;
template <typename R, typename... Args> class FunctionRef<R(Args...)> {
  public:
    template <typename F>
        requires(!is_inst<F, FunctionRef>) && (!is_inst<F, absl::FunctionRef>)
    FunctionRef(const F &) {}
};
struct S {};
void f() { FunctionRef<void()> r(S{}); }
// EXPECT: _ZN11FunctionRefIFvvEEC2I1SQaant7is_instITL0__S_Ent7is_instIS4_N4absl11FunctionRefEEEERKT_
