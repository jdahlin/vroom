/* [namespace.udecl], [temp.names]/3: a member template brought in by a
   using-declaration through a dependent alias of a base, used as a
   template-name in a derived class (LLVM's TrailingObjects OverloadToken) */
struct TB { protected: template <class T> struct OverloadToken {}; };
template <class B, class T> struct Impl : TB {};
template <class B, class... Ts> class TO : private Impl<B, Ts...> {
  using ParentType = typename TO::Impl;
public:
  using ParentType::OverloadToken;
};
struct X : TO<X, int> {
  int numTrailingObjects(OverloadToken<int *>) const { return 3; }
  int get() const { return numTrailingObjects(OverloadToken<int *>()); }
};
int main() { X x; return x.get() == 3 ? 0 : 1; }
