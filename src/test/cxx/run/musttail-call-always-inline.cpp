// [impl.clang]: a musttail call of an always_inline function stays a call
// (protobuf's table-driven parser tail calls its always_inline handlers)
__attribute__((always_inline)) inline int leaf(int x)
{
    return x + 1;
}

__attribute__((noinline)) int chain(int x)
{
    [[clang::musttail]] return leaf(x);
}

__attribute__((always_inline)) inline int forward(int x)
{
    [[clang::musttail]] return chain(x);
}

int main()
{
    if (forward(1) != 2)
        return 2;
    if (chain(41) != 42)
        return 1;
    return 0;
}
