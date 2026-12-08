/* [stmt.label]: a case label or label in the substatement a constant
   condition does not select is still reached */
extern "C" int printf(const char *, ...);

constexpr int limit = 3;

static int cases(int k)
{
    int r = 0;
    switch (k) {
    case 0:
        if (limit < 0) {
            r += 100;
        case 1:
            r += 2;
        } else {
            r += 4;
        }
        break;
    case 5:
        if constexpr (limit == 3)
            r = 8;
        else
            r = 9;
        break;
    case 6:
        if (limit == 3) {
            r += 16;
        } else {
        default:
            r += 32;
        }
        r += 1;
    }
    return r;
}

static int jump(int k)
{
    int r = 0;
    if (k)
        goto inside;
    if (limit > 5) {
    inside:
        r = 10;
    }
    return r;
}

int main()
{
    for (int i = 0; i < 8; i++)
        printf("%d ", cases(i));
    printf("%d %d\n", jump(0), jump(1));
    return 0;
}
