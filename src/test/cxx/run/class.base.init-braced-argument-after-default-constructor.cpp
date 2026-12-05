// [class.base.init]/7, [over.match.ctor]: m({1}) is a direct-initialization
// whose argument is the list, so the explicit constructor from the
// container is chosen even when a default constructor is declared first
// (std::stack<E> s({E::NORMAL}) in clang's FormatTokenLexer.cpp).
namespace std {
template <class T> class initializer_list {
    const T *first;
    decltype(sizeof 0) count;

public:
    initializer_list() : first(nullptr), count(0) {}
    const T *begin() const { return first; }
    const T *end() const { return first + count; }
};
} // namespace std
template <class T> struct Container {
    T first = T();
    int size = 0;
    Container() {}
    Container(std::initializer_list<T> l)
    {
        for (const T &x : l) {
            if (!size)
                first = x;
            size++;
        }
    }
};
template <class T, class C = Container<T>> struct Stack {
    C c;
    Stack() : c() {}
    explicit Stack(const C &x) : c(x) {}
    T top() const { return c.first; }
};
enum class State { normal = 3, other };
struct Lexer {
    Stack<State> states;
    Lexer() : states({State::normal}) {}
};
int main()
{
    Lexer l;
    return l.states.top() == State::normal && l.states.c.size == 1 ? 0 : 1;
}
