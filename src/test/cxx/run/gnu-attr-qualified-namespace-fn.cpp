// [ext.gnu]: allow noinline, always_inline, weak, and visibility GNU attributes
// on namespace-qualified function definitions.

namespace ns {
int f(int x);
bool g();
} // namespace ns

__attribute__((noinline)) int ns::f(int x) { return x + 1; }
__attribute__((weak)) bool ns::g() { return true; }

int main() {
    if (ns::f(41) != 42 || !ns::g())
        return 1;
    return 0;
}
