// A using-declaration after a template, of a class the template's block
// scope using-directive also finds elsewhere (V8's `using ::v8::Symbol;`
// after test-api.h's `using namespace v8::internal;`): the template's
// lookup does not see it.
namespace v8 {
class Symbol;
}
namespace v8::internal {
class Symbol {
  public:
    int a = 3;
};
} // namespace v8::internal
template <class To, class T> To *As(T *p) { return p; }
template <class T> int f(T *p) {
    using namespace v8::internal;
    return As<Symbol>(p)->a;
}
using ::v8::Symbol;

int main()
{
    v8::internal::Symbol s;
    return f(&s) - 3;
}
