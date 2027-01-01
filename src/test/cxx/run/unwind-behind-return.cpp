//% flags -fexceptions
// A function that returns in several places, each with its own epilogue, throws from a call that stands behind
// them: there the frame is whole again, and the caller's registers and stack are where the unwind table says.
namespace
{

volatile int sink;

[[gnu::noinline]] int work(int a, int b)
{
    if (b == 77)
        throw a;
    sink = a;
    return a + b;
}

[[gnu::noinline]] int find(int a, int b, int c, int last)
{
    int r = work(a, b);
    if (r == c)
        return work(r, 1) + a;
    r += work(r, c);
    if (r == a)
        return work(b, 2) + c;
    r = work(r, a);
    if (r == b)
        return work(c, 3) * b;
    return work(r, last) + b + c;
}

[[gnu::noinline]] int keeps(int a, int b, int c, int last)
{
    int before = work(a, c) * 3, other = work(b, c) * 5;
    int found = find(a, b, c, last);
    return found + before * other + a - b;
}

} // namespace

int main(int count, char **)
{
    int a = count * 3, b = count * 5, c = count * 7, d = count * 11, e = count * 13;
    int caught = 0;

    for (int i = 0; i < 3; i++) {
        try {
            sink = keeps(a + i, b, c, 77);
            return 1;
        } catch (int value) {
            // r = a + b, r += r + c, r += a
            if (value != 2 * (a + i + b) + c + a + i || a != 3 || b != 5 || c != 7 || d != 11 || e != 13)
                return 2;
            caught++;
        }
    }
    if (caught != 3)
        return 3;
    // (each of the ways that return)
    if (find(3, 5, 8, 0) != 8 + 1 + 3 || find(3, -2, 1, 0) != 1 + 1 + 3 || find(-11, 5, 1, 0) != 5 + 2 + 1)
        return 4;
    return 0;
}
