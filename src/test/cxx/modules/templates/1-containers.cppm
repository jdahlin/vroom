export module containers;
int growth(int n) { return n * 2 + 1; }
template <class T> T pass(T t) { return t; }
export template <class T, int N> struct Stack {
    T items[N];
    int size = 0;
    void push(T t) { items[size++] = pass(t); }
    T pop() { return items[--size]; }
    int room() const { return growth(N) - size; }
    friend int length(const Stack &s) { return s.size; }
    static inline int made = 0;
};
export template <class T> auto apply(T t) { return measure(t); }
export template <class T> T largest(T a, T b) { return a < b ? b : a; }
export template <> int largest<int>(int a, int b) { return (a < b ? b : a) + 100; }
export template <class T> concept Small = sizeof(T) <= 4;
export template <class T> int constrained(T) { return 1; }
export template <Small T> int constrained(T) { return 2; }
export template struct Stack<char, 3>;
