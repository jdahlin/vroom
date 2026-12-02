// `x = {}` for a class whose copy and move assignment are defaulted and
// declared: the braced right operand makes a temporary X, so the move
// assignment is chosen ([over.ics.rank]/3.2.3), as with optional = {}.
struct Box {
    int a = 5;
    int *p = nullptr;
    Box() = default;
    Box(const Box &) = default;
    Box(Box &&) = default;
    Box &operator=(const Box &) = default;
    Box &operator=(Box &&) = default;
    explicit Box(int x) : a(x) {}
};

int main() {
    int v = 0;
    Box b(9);
    b.p = &v;
    b = {};
    if (b.a != 5 || b.p != nullptr)
        return 1;
    return 0;
}
