// [module.context]: a template's own names are its unit's, and its argument-dependent ones the caller's too
import containers;
namespace own {
struct Length { int n; };
int measure(Length l) { return l.n * 3; }
}
int growth(int) { return -1; }
int main() {
    Stack<int, 4> s;
    s.push(5);
    s.push(6);
    if (s.pop() != 6) return 1;
    if (s.room() != 8) return 2;
    if (length(s) != 1) return 3;
    if (apply(own::Length{4}) != 12) return 4;
    if (largest(2, 3) != 103) return 5;
    if (largest(2L, 3L) != 3) return 6;
    if (constrained(1) != 2 || constrained(1.0) != 1) return 7;
    Stack<char, 3> c;
    c.push('x');
    if (c.pop() != 'x' || c.room() != 7) return 8;
    if (Stack<int, 4>::made != 0) return 9;
    return growth(0) + 1;
}
