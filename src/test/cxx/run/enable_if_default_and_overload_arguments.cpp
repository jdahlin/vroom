// a function with an enable_if condition called with a default argument,
// or with an overload set as an argument: still a call to it
void h(int) {}
void h(char) {}
int g(int n = 1) __attribute__((enable_if(n > 0, "pos"))) { return n; }
int k(int n, void (*p)(int)) __attribute__((enable_if(n > 0, "pos")))
{
    p(1);
    return n;
}
int main() { return g() + g(2) + k(1, h) == 4 ? 0 : 1; }
