/* [abi:expressions]: a requires-clause that calls a namespace's one
   function of a name with template parameters and an enumerator as
   arguments, alone and in a fold: cl L_Z <encoding> E <arguments> E
   (V8's Module::TransitionStatus) */
namespace std { inline namespace __Cr {
template <class A, class B> inline constexpr bool is_same_v = __is_same(A, B);
} }
namespace v8 { namespace internal {
enum Status { kA, kB, kEvaluatedError };
constexpr bool IsValidTransition(Status a, Status b) { return a != b; }
template <class T> struct Handle { Handle() {} };
template <class T> struct DirectHandle { DirectHandle() {} };
struct Cyc {};
struct Module {
  template <class M, Status... S> struct InState {};
  template <Status kTo, template <typename> class Holder, typename ModuleT, Status... kStates>
    requires((IsValidTransition(kStates, kTo) && ...) &&
             (std::is_same_v<Holder<ModuleT>, Handle<ModuleT>> ||
              std::is_same_v<Holder<ModuleT>, DirectHandle<ModuleT>>))
  static inline Holder<InState<ModuleT, kTo>> TransitionStatus(
      Holder<InState<ModuleT, kStates...>> module) { return {}; }
  template <template <typename> class Holder, typename ModuleT, Status... kStates>
    requires((IsValidTransition(kStates, kEvaluatedError) && ...) &&
             (std::is_same_v<Holder<ModuleT>, Handle<ModuleT>> ||
              std::is_same_v<Holder<ModuleT>, DirectHandle<ModuleT>>))
  static inline Holder<InState<ModuleT, kEvaluatedError>> RecordError(
      int* i, Holder<InState<ModuleT, kStates...>> module) { return {}; }
};
template <Status A, Status B> requires(IsValidTransition(A, B)) int g() { return 1; }
}}
int main() {
  using namespace v8::internal;
  Handle<Module::InState<Cyc, kA, kB>> h;
  int x = 0;
  int* i = &x;
  Module::TransitionStatus<kEvaluatedError>(h);
  Module::RecordError(i, h);
  return g<kA, kB>() - 1;
}
