// A second using-declaration of N::X, after N declared a variable X that
// hides its class X, binds the variable; struct X still names the class.
namespace N {
struct X {
    int a;
};
} // namespace N
using N::X;
namespace N {
int X = 5;
}
using N::X;

int main()
{
    if (&X != &N::X || X != 5)
        return 1;
    struct X x;
    x.a = 3;
    return x.a - 3;
}
