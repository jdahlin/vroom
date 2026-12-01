// [expr.ref]/2, [expr.prim.req]: a member template-id naming a nonexistent
// member is ill-formed, so a requires-expression testing it evaluates to false.

struct With {
    template <class T> void mark(T *) {}
};

struct Without {};

template <class Node, class Base>
concept HasMark = requires(Base *b, Node *n) { b->template mark<Node>(n); };

static_assert(HasMark<int, With>);
static_assert(!HasMark<int, Without>);

int main() { return 0; }
