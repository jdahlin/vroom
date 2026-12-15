// [stmt.switch] through the direct VIR builder: fallthrough, a default in
// the middle, a GNU case range, nested switches, continue of the
// enclosing loop, a constant condition, no default.
/* cxx-run-vflags: -fvir-cxx=only */
enum class Color : unsigned char { red, green, blue };

int classify(int x)
{
    int r = 0;
    switch (x) {
    case -3:
        r += 1;
        [[fallthrough]];
    case 0:
        r += 10;
        break;
    default:
        r = -1;
        break;
    case 5 ... 9:
        r = 50 + x;
        break;
    case 100:
        return 1000;
    }
    return r;
}

int nested(int a, int b)
{
    switch (a) {
    case 1:
        switch (b) {
        case 1:
            return 11;
        default:
            break;
        }
        return 10;
    case 2:
        if (b) {
        case 3:
            return 30 + b;
        }
        return 20;
    }
    return 0;
}

int loop(int n)
{
    int sum = 0;
    for (int i = 0; i < n; i++) {
        switch (i % 3) {
        case 0:
            continue;
        case 1:
            sum += i;
            break;
        }
        sum += 100;
    }
    return sum;
}

int color(Color c)
{
    switch (c) {
    case Color::red:
        return 1;
    case Color::green:
        return 2;
    case Color::blue:
        return 3;
    }
    return 0;
}

long long wide(long long x)
{
    switch (x) {
    case 0x100000000LL:
        return 1;
    case -0x100000000LL:
        return 2;
    }
    return 3;
}

int constant()
{
    switch (2) {
    case 1:
        return 10;
    case 2:
        return 20;
    }
    return 0;
}

int main()
{
    if (classify(-3) != 11 || classify(0) != 10 || classify(1) != -1 ||
        classify(7) != 57 || classify(100) != 1000 || classify(10) != -1)
        return 1;
    if (nested(1, 1) != 11 || nested(1, 0) != 10 || nested(2, 1) != 31 ||
        nested(2, 0) != 20 || nested(3, 4) != 34 || nested(9, 9) != 0)
        return 2;
    if (loop(7) != 1 + 4 + 400)
        return 3;
    if (color(Color::green) != 2 || color(Color::blue) != 3)
        return 4;
    if (wide(0x100000000LL) != 1 || wide(-0x100000000LL) != 2 || wide(0) != 3)
        return 5;
    if (constant() != 20)
        return 6;
    return 0;
}
