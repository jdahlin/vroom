// a member function's pass_object_size parameter leaves no mark on the next
// declaration: the declaration of g is an ordinary one, as clang's.
struct A {
    int f(const void *p __attribute__((pass_object_size(0))));
};
int g(int);
int g(int x) { return x + 1; }
int main() { return g(0) - 1; }
