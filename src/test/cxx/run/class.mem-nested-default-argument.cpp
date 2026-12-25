/* cxx-run-flags: -std=c++20 -fsema2 */
// [class.mem]/6: the default argument of a nested class's constructor is
// analysed with the outermost class complete; the implicit default constructor
// of a class with such a member uses it all the same
class Stack {
  public:
    struct State {
        explicit State(const int &from = int(initial)) : box(from) {}
        int box;
        int index = 1;
    };
    struct Pair {
        State first, second;
    };
    int sum() const { return state.box + pair.second.box + pair.first.index; }

  private:
    enum { initial = 7 };
    State state;
    Pair pair;
};
struct Mapper {
    Mapper();
    Stack stack;
};
Mapper::Mapper() {}
struct Defaulted {
    struct Inner {
        Inner(int n = 3) : n(n) {}
        int n;
    };
    Inner inner;
    Defaulted() = default;
};

int main()
{
    Mapper m;
    Stack::Pair p;
    Defaulted d;
    if (m.stack.sum() != 15 || p.first.box != 7 || d.inner.n != 3)
        return 1;
    m.stack = {};
    return m.stack.sum() != 15;
}
