/* [temp.alias]/2, [temp.variadic]: an alias template expanding its non-type
   pack (InState<kStates...> = Module::InState<STM, kStates...>) named with a
   template parameter (InState<kFrom>) keeps that parameter: the member
   template's symbol is clang's (XT_, not a constant of its position) */
template <class T> struct H { T *p; };
struct Module {
  enum Status { kPre, kLinking, kLinked };
  template <class ModuleT, Status... kStates> class InState {};
};
struct STM : Module {
  template <Status... kStates> using InState = Module::InState<STM, kStates...>;
  template <Status kFrom> static int TC(H<InState<kFrom>> m) { return kFrom; }
};
int main() { return STM::TC<STM::kLinking>(H<STM::InState<STM::kLinking>>{}) - 1; }
