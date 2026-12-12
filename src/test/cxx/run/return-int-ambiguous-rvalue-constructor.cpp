// [class.copy.elision]/3 (before C++23): returning an int tries int&& first;
// two constructors taking int&& are ambiguous there, and the second
// resolution as an lvalue picks R(int &), as clang's.
struct R {
    R(int &&);
    R(int &&, int = 0);
    R(int &) : v(1) {}
    int v = 0;
};
R f()
{
    int i = 1;
    return i;
}
R::R(int &&) {}
R::R(int &&, int) {}
int main() { return f().v - 1; }
