/* cxx-run-flags: -std=c++20 */
// [basic.scope.pdecl]/1: a member declared after a type-constraint does not
// hide the concept it names.
template <class T> concept isSmall = sizeof(T) <= 4;
struct L {
    template <class G, isSmall A, isSmall B> int f(A a, B b) { return a + b; }
    int u() { return f<int>(1, 2) + isSmall(1); }
    int isSmall(int x) { return x; }
};

int main() { return L().u() != 4; }
