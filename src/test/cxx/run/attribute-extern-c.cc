// Leading GNU attributes before extern "C" linkage-specification ([ext.gnu],
// [dcl.link]).

__attribute__((visibility("default"))) extern "C" int add_c(int a, int b)
{
    return a + b;
}

__attribute__((visibility("default"))) extern "C" {
int mul_c(int a, int b) { return a * b; }
}

int main()
{
    if (add_c(3, 4) != 7)
        return 1;
    if (mul_c(3, 4) != 12)
        return 2;
    return 0;
}
