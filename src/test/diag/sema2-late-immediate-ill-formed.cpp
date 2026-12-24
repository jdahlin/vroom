/* diag-vxx-flags: -std=c++20 -fsema2 -fsyntax-only */
/* [expr.const]/13 with P2564R3: what makes a function immediate, before and
   after its definition; the operands of attributes and builtins */
consteval int id(int i) { return i; }
consteval int undefined(int);

template <typename T> constexpr int forward(T t);
auto address = &forward<int>;
template <typename T> constexpr int forward(T t) { return id(t); }

struct Member { int x = undefined(42); };
constexpr Member aggregate(auto) { return Member{}; }
consteval void none() {}
template <typename> constexpr int takes_address(int) { auto p = &none; return 1; }
void uses() {
    int a = 1;
    takes_address<int>(a);
    aggregate(0);
}

struct Immediate { consteval Immediate(int); };
struct Simple { constexpr Simple(int) {} };
struct Inherits : Simple { int y = 10; Immediate x = y; using Simple::Simple; };
Inherits inherits(0);

struct Object { int n = 1; constexpr int get() const { return n; } };
void lambdas() {
    Object s;
    auto l = []<int I = s.get()>() { return I; };
}

void traps() {
    const char *text = "text";
    __builtin_verbose_trap(text, "reason");
    __builtin_verbose_trap("a$b", "reason");
}
void assumes(int x) {
    [[assume(x > 0)]] int y = 1;
}
void function_type() { using F = void(); new F; }
int (^block)(int);
