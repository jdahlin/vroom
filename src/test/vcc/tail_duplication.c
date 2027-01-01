/* The two ways of an operation's test each find the next operation by themselves (vir/pass/tail-duplication.cpp); one
   interpreter's operations read what the block that all go through made, and it stays one. */
#include <stdio.h>

static long run(const unsigned char *code, long a, long b)
{
    long steps = 0;

#define NEXT                                                                                                             \
    goto *(*code == 0 ? &&op_end : *code == 1 ? &&op_add : *code == 2 ? &&op_skip_if : &&op_half)

    NEXT;
op_add:
    a += b;
    code++;
    steps++;
    NEXT;
op_skip_if: /* skips as many as the next byte says when a is odd */
    if (a & 1)
        code += code[1];
    else
        b++;
    code += 2;
    steps++;
    NEXT;
op_half:
    a = a / 2 + 1;
    code++;
    steps++;
    NEXT;
op_end:
    return a * 1000 + steps;
#undef NEXT
}

/* its operations are bits of a number, so that it ends whatever it is given */
long seen[4];
long by_bits(long code, long a, long b)
{
    long left = code & 31;

    goto *(a & 1 ? &&op_add : &&op_test);
op_add:
    a += b;
    if (--left <= 0)
        return a;
    goto *(a & 4 ? &&op_add : &&op_test);
op_test:
    if (--left <= 0)
        return a - b;
    if (a & 2) {
        seen[left & 3] += a;
        a ^= code;
    } else {
        b++;
    }
    a = (a >> 1) + 5;
    goto *(a & 8 ? &&op_add : &&op_test);
}

static long through_one(const unsigned char *code, long a)
{
    long scaled;

next:
    scaled = a * 3;
    goto *(*code == 0 ? &&op_end : *code == 1 ? &&op_add : &&op_skip_if);
op_add:
    a = scaled + 1;
    code++;
    goto next;
op_skip_if:
    if (scaled & 1)
        code += 2;
    else
        code++;
    a++;
    goto next;
op_end:
    return scaled;
}

int main(void)
{
    static const unsigned char programs[][10] = {
        {0}, {1, 0}, {2, 1, 1, 0}, {2, 1, 3, 1, 2, 2, 1, 1, 0}, {3, 2, 2, 1, 1, 3, 2, 0, 1, 0}};
    static const unsigned char others[][8] = {{0}, {1, 1, 0}, {2, 1, 1, 0}, {1, 2, 2, 1, 2, 1, 0}};

    for (unsigned p = 0; p < sizeof programs / sizeof *programs; p++)
        for (long a = 4; a < 7; a++)
            printf("%ld ", run(programs[p], a, 3));
    printf("\n");
    for (unsigned p = 0; p < sizeof others / sizeof *others; p++)
        for (long a = 4; a < 6; a++)
            printf("%ld ", through_one(others[p], a));
    printf("\n");
    for (long code = 0; code < 40; code += 3)
        printf("%ld ", by_bits(code * 77, code, code ^ 5));
    printf("%ld %ld %ld %ld\n", seen[0], seen[1], seen[2], seen[3]);
    return 0;
}
