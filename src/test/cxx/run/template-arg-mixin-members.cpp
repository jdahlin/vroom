// [class.member.lookup]: a class deriving from a template specialization
// whose bases depend on its template-template arguments searches members
// (such as nested enums and fields) of those class template arguments.

template <class Next> struct Reducer : public Next {
    enum class State { kPending, kReady };
    State state = State::kPending;
};

template <class Next> struct Visitor : public Next {
    int count = 0;
};

template <template <class> class... Mixins> struct Stack;

struct Bottom {
    int base_val = 40;
};

template <template <class> class M, template <class> class... Rest>
struct Stack<M, Rest...> {
    using type = M<typename Stack<Rest...>::type>;
};

template <> struct Stack<> {
    using type = Bottom;
};

template <template <class> class... Mixins>
struct Assembler : public Stack<Mixins...>::type {};

struct Derived : public Assembler<Reducer, Visitor> {
    int run() {
        state = State::kReady;
        if (state != State::kReady)
            return 1;
        switch (state) {
        case State::kPending:
            return 2;
        case State::kReady:
            count = 2;
            return base_val + count;
        }
        return 3;
    }
};

int main() {
    Derived d;
    return d.run() == 42 ? 0 : 1;
}
