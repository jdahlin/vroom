/* [temp.over.link], [temp.deduct.type]/9: an out-of-class definition of a
   member template whose parameter types pass a non-type template parameter
   to a non-type parameter pack (InState<STM, kFrom> for Status... kStates)
   matches its declaration (V8's SourceTextModule::TransitionComponent in
   source-text-module.cc) */
template <class T> struct H { T *p; };
template <class T> struct L { T *first; };
struct Module {
  enum Status { kPre, kLinking, kLinked };
  template <class ModuleT, Status... kStates> class InState;
  int status = 0;
};
template <class ModuleT, Module::Status... kStates> class Module::InState : public ModuleT {};
struct STM : Module {
  template <Status... kStates> using InState = Module::InState<STM, kStates...>;
  template <Status kFrom, class Fn>
  static void TC(H<InState<kFrom>> m, L<H<InState<kFrom>>> *stack, Status trace, Fn &&f);
  static int go();
};
template <Module::Status kFrom, class Fn>
void STM::TC(H<InState<kFrom>> m, L<H<InState<kFrom>>> *stack, Status trace, Fn &&f) {
  m.p->status = trace;
  f(stack);
}
int STM::go() {
  InState<kLinking> x;
  H<InState<kLinking>> h{&x};
  L<H<InState<kLinking>>> l{&h};
  int seen = 0;
  TC<kLinking>(h, &l, kLinked, [&](L<H<InState<kLinking>>> *s) { seen = s->first == &h; });
  return x.status + seen;
}
int main() { return STM::go() - 3; }
