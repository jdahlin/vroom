/* [dcl.fct.def.general]/2: a by-value parameter type instantiated for the
   calling convention does not disturb the definition it is a parameter of:
   F stays declared in the body (LLVM's StringRef::find_if) */
template <typename Fn> class function_ref;
template <typename Ret, typename... Params> class function_ref<Ret(Params...)> {
  Ret (*callback)(long, Params...) = nullptr;
  long callable;
  template <typename C> static Ret cb(long c, Params... ps) { return (*reinterpret_cast<C *>(c))(ps...); }
public:
  template <typename C> function_ref(C &&c) : callback(cb<C>), callable(reinterpret_cast<long>(&c)) {}
  Ret operator()(Params... ps) const { return callback(callable, ps...); }
};
struct S {
  const char *p;
  unsigned long find_if(function_ref<bool(char)> F) const {
    for (unsigned long i = 0; p[i]; i++) if (F(p[i])) return i;
    return ~0ul;
  }
};
int main() { S s{"abc"}; return (int)s.find_if([](char c) { return c == 'b'; }) - 1; }
