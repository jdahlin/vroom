// Constant integer reinterpret_cast to pointer in static variable initializer
// (e.g. sentinel pointer `reinterpret_cast<T*>(1)`).

struct Node {
    int x;
};

static Node *const kSentinel = reinterpret_cast<Node *>(1);

int main() { return reinterpret_cast<unsigned long>(kSentinel) == 1 ? 0 : 1; }
