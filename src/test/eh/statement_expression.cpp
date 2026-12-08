// The C++ half of statement_expression.c: each call of may_throw throws in turn, and the order of
// the cleanups is clang's.
extern "C" int puts(const char *);
extern "C" int strcmp(const char *, const char *);

static char order[1024];
static int length;
static void add(char c)
{
    order[length++] = c;
}
static void add(const char *p)
{
    while (*p)
        add(*p++);
}

extern "C" {
int in_initializer();
void in_loop();
void nested();
}

static int step, throw_at;

extern "C" void may_throw()
{
    if (step++ == throw_at)
        throw 1;
}
extern "C" void note(int *p)
{
    add(static_cast<char>('0' + *p % 10));
}

static void run(void (*f)())
{
    for (int k = 0;; k++) {
        step = 0;
        throw_at = k;
        try {
            f();
        } catch (int) {
            add("! ");
            continue;
        }
        add(". ");
        return;
    }
}

int main()
{
    run([] { in_initializer(); });
    run(in_loop);
    run(nested);
    puts(order);
    return strcmp(order, "1! 1. 32! 32! 342! 3432! 3432! 34342! 343432! 343432. 65! 65! 651! 651. ") != 0;
}
