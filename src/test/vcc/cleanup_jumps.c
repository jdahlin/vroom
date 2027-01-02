/* [ext:gnu_attributes] cleanup: each way out of a scope runs the cleanups of the scopes it leaves, innermost first,
   and no other: goto forward and back, out of and in a statement expression, break, continue, a switch in a loop,
   return of a value taken before they run, with variable length arrays between. */
int printf(const char *, ...);

static void note(int *p)
{
    printf(" ~%d", *p);
    *p = -*p;
}
#define HELD(name, n) __attribute__((cleanup(note))) int name = n

struct big {
    long a[5];
};
static struct big shared = {{1, 2, 3, 4, 5}};
static void clear(int *p)
{
    (void)p;
    shared.a[4] = 50;
}

static int by_goto(int n)
{
    int turns = 0;
    HELD(a, 1);
again: {
    HELD(b, 2);
    char room[n + turns];
    room[0] = (char)n;
    {
        HELD(c, 3);
        if (++turns < 3)
            goto again;
        if (room[0] == 7)
            goto inner_out;
        goto out;
    }
inner_out:
    printf(" in");
}
out:
    printf(" out");
    return a;
}

static int in_expression(int n)
{
    HELD(a, 1);
    int v = ({
        HELD(b, 2);
        int r = b;
        if (n > 3)
            goto skip;
        r += 10;
    skip:
        r + n;
    });
    printf(" v%d", v);
    v += ({
        HELD(c, 3);
        if (n == 5)
            goto done;
        c;
    });
    printf(" w%d", v);
done:
    return v;
}

static int in_loops(int n)
{
    int sum = 0;
    for (HELD(i, 1); i < n; i++) {
        HELD(b, 10 * i);
        switch (i) {
        case 2: {
            HELD(c, 100);
            continue;
        }
        case 4: {
            HELD(d, 200);
            break;
        }
        case 5:
            goto leave;
        }
        sum += b;
    }
leave:
    while (1) {
        HELD(e, 300);
        if (sum)
            break;
    }
    return sum;
}

static struct big returned(void)
{
    __attribute__((cleanup(clear))) int a = 0;
    return shared;
}

static int scalar(void)
{
    HELD(a, 9);
    return a;
}

/* the stack is given back at each turn, however the body is left */
static long arrays(int n)
{
    long low = 0, high = 0;
    for (int i = 0; i < 100000; i++) {
        char a[n];
        char *volatile p = a;
        p[0] = 1;
        long at = (long)p;
        if (!i || at < low)
            low = at;
        if (!i || at > high)
            high = at;
        if (i % 3 == 0)
            continue;
        if (i % 3 == 1)
            goto next;
        {
            char b[n + i % 7];
            p = b;
            p[0] = 2;
            if (i % 2)
                goto next;
        }
    next:;
    }
    return high - low;
}

int main(void)
{
    printf(" = %d\n", by_goto(7));
    printf(" = %d\n", by_goto(6));
    for (int i = 3; i < 6; i++)
        printf(" = %d\n", in_expression(i));
    printf(" = %d\n", in_loops(9));
    printf(" = %d\n", in_loops(2));
    printf("%ld\n", returned().a[4]);
    printf(" = %d\n", scalar());
    printf("%d\n", arrays(4096) < 65536);
    return 0;
}
