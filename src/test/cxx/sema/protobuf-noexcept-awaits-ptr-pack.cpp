// Protobuf src/google/protobuf/json/internal/unparser.cc and
// untyped_message.cc: defer noexcept-specifiers of class template
// specializations whose type arguments (including through pointers,
// references, or parameter packs, as in std::unique_ptr<Box<Node>>,
// std::tuple<Box<Node>*>, and std::pair<Box<Node>*, int>) refer to an
// incomplete class being defined.
// EXPECT: pass
#include <memory>
#include <tuple>
#include <utility>

template <typename T>
struct Box {
    T x;
};

struct Node {
    std::pair<Box<Node> *, int> p;
    std::tuple<Box<Node> *> t;
    std::unique_ptr<Box<Node>> child;
};

Node make()
{
    return {};
}

int main()
{
    Node n = make();
    return n.child ? 1 : 0;
}
