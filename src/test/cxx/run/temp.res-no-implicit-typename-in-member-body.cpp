/* [temp.res.general]/4, [dcl.ambig.res]/1: in a member function's body,
   E e(UP::f()); with UP a dependent base is a variable: UP::f is no type
   without typename there (only a member-declaration's own parameters
   assume it; llvm-libc's FPRepImpl::get_explicit_exponent in V8) */
struct E { constexpr explicit E(unsigned v) : v(v) {} unsigned v; };
template <int K> struct Base { constexpr unsigned biased() const { return K; } };
template <int K> struct Impl : Base<K> {
  using UP = Base<K>;
  constexpr unsigned get() const {
    E e(UP::biased());
    return e.v;
  }
};
int main() { return Impl<3>().get() - 3; }
