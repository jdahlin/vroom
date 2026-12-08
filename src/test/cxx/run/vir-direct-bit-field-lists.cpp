/* bit-fields in an aggregate's initializer list, an unnamed one skipped */
struct S {
    unsigned a : 3;
    unsigned : 5;
    int b : 8;
    int c;
};
__attribute__((noinline)) int sum(int x)
{
    S s = {5u, x, 1000};
    return static_cast<int>(s.a) * 10000 + s.b * 10 + s.c;
}
int main()
{
    return sum(-3) != 50000 - 30 + 1000;
}
