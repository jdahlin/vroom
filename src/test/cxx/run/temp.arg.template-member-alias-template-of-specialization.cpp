// [temp.arg.template]/1, [abi:mangle.template-arg]: a member alias template of
// a class template specialization as a template template argument is
// mangled as clang does, N <the specialization> <its name> E
// (LLVM's WrapperFunction<Sig>::ResultSerializer given to
// WrapperFunctionHandlerHelper).

namespace d {
template <class Tag, class R> struct serializer { static int run(R r) { return r + sizeof(Tag); } };
template <class F, template <class> class S> struct helper {
    template <class H> static int apply(H h) { return S<int>::run(h()); }
};
}
template <class Sig> struct wrapper;
template <class Ret, class... A> struct wrapper<Ret(A...)> {
  private:
    template <class R> using serializer = d::serializer<Ret, R>;
  public:
    template <class H> static int handle(H h) { return d::helper<H, serializer>::apply(h); }
};
int seven() { return 7; }
int main() { return wrapper<char(int)>::handle(seven) != 8; }
