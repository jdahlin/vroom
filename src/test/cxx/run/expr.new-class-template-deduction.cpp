// [dcl.type.class.deduct]/2: a deduced class type in a new-expression,
// new (A) LiteralT(nullptr) (clang's ThreadSafetyCommon.cpp): the guides
// of the constructors deduce the arguments.
typedef decltype(sizeof 0) size_t;
void *operator new(size_t, void *p) noexcept { return p; }
struct Base { int kind; };
template <class T> struct LiteralT : Base {
  LiteralT(T v) : Base{sizeof(T)}, value(v) {}
  T value;
};
alignas(16) char buffer[64];
int main() {
  Base *a = new (buffer) LiteralT(nullptr);
  if (a->kind != sizeof(void *))
    return 1;
  LiteralT<char> *b = new (buffer) LiteralT('x');
  return b->value == 'x' ? 0 : 2;
}
