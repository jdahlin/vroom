//% flags -fno-jump-tables
// #2251: a switch of comparisons chooses as one with a table does.
__attribute__((noinline)) int at(signed char x)
{
    switch (x) {
    case -128: return 1;
    case -3: return 7;
    case -2: return 1900;
    case -1: return 3;
    case 0: return 77;
    case 1: return 12;
    case 2: return 9999;
    case 3: return 5;
    case 127: return 2;
    }
    return 0;
}
int main()
{
    int sum = 0;
    for (int i = -128; i < 128; i++)
        sum += at(static_cast<signed char>(i)) * (i + 200);
    return sum != 72 + 7 * 197 + 1900 * 198 + 3 * 199 + 77 * 200 + 12 * 201 +
                      9999 * 202 + 5 * 203 + 2 * 327;
}
