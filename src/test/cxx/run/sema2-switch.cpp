/* cxx-run-flags: -std=c++20 -fsema2 */
/* sema2: [stmt.switch] the matching case label, else default, else past
   the statement; fallthrough to the next label, break out of the
   switch, continue of an enclosing loop, case values converted to the
   promoted condition's type, scoped enumerations; [dcl.attr.fallthrough]
   and [dcl.attr.likelihood] on statements */
enum class Colour : char { Red, Green, Blue };

int classify(int v)
{
    switch (v) {
    case -1:
        return 10;
    case 0:
    case 1:
        return 11;
    case 'a':
        v = 7;
        [[fallthrough]];
    case 2:
        return v + 20;
    default:
        return 30;
    case 1000000:
        break;
    }
    return 40;
}

int name(Colour c)
{
    switch (c) {
    case Colour::Red:
        return 1;
    case Colour::Green:
        return 2;
    }
    return 3;
}

int wide(long long v)
{
    switch (v) {
    case 1LL << 40:
        return 1;
    case -5:
        return 2;
    }
    return 0;
}

int attributed(int v)
{
    int r = 0;
    switch (v) {
    case 1:
        if (v) [[likely]] {
            r += 1;
            [[fallthrough]];
        } else [[unlikely]] {
            r += 100;
        }
    case 2:
        r += 10;
        __attribute__((fallthrough));
    case 3:
        r += 20;
        [[clang::fallthrough]];
    default:
        [[likely]] r += 1000;
    }
    return r;
}

int main()
{
    if (attributed(1) != 1031 || attributed(3) != 1020 || attributed(9) != 1000)
        return 6;
    if (classify(-1) != 10 || classify(1) != 11 || classify('a') != 27 ||
        classify(2) != 22 || classify(5) != 30 || classify(1000000) != 40)
        return 1;
    if (name(Colour::Green) != 2 || name(Colour::Blue) != 3)
        return 2;
    if (wide(1LL << 40) != 1 || wide(-5) != 2 || wide(5) != 0)
        return 3;
    int odd = 0;
    for (int i = 0; i < 6; i++) {
        switch (i % 2) {
        case 0:
            continue;
        default:
            break;
        }
        odd++;
    }
    if (odd != 3)
        return 4;
    unsigned char small = 200;
    switch (small) {
    case 200:
        break;
    default:
        return 5;
    }
    return 0;
}
