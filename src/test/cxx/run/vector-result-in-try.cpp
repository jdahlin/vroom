//% flags -fexceptions
// A vector that a call returns inside a try block is moved whole out of the result
// register (arm64 moved its first 4 bytes).
typedef int V __attribute__((vector_size(16)));

[[gnu::noinline]] V made(int x)
{
    if (x > 100)
        throw x;
    return V{x, x + 1, x + 2, x + 3};
}

[[gnu::noinline]] int sum(V a, V b, V c)
{
    V all = a + b * 10 + c * 100;
    return all[0] + all[1] * 2 + all[2] * 3 + all[3] * 4;
}

int main()
{
    int found = 0;
    try {
        // (each but the first goes to another register than the one it comes in)
        found = sum(made(1), made(2), made(3));
        made(101);
    } catch (int thrown) {
        found += thrown;
    }
    V a = {1, 2, 3, 4}, b = {2, 3, 4, 5}, c = {3, 4, 5, 6};
    return found != sum(a, b, c) + 101;
}
