/* More than 1024 cleanup variables in one scope (a C++ fold over a few
   hundred temporaries with destructors makes this many): x86-64's walker
   had a fixed array.  Every cleanup runs, in reverse order. */
static int expected = 1280;
static int wrong;

static void count(int *p)
{
    if (*p != expected)
        wrong = 1;
    expected--;
}

#define ONE int __COUNTER_NAME(__COUNTER__) __attribute__((cleanup(count))) = ++n;
#define __COUNTER_NAME(c) __COUNTER_NAME2(c)
#define __COUNTER_NAME2(c) v##c
#define FOUR ONE ONE ONE ONE
#define SIXTEEN FOUR FOUR FOUR FOUR
#define SIXTY_FOUR SIXTEEN SIXTEEN SIXTEEN SIXTEEN
#define BLOCK SIXTY_FOUR SIXTY_FOUR SIXTY_FOUR SIXTY_FOUR

static void declare(void)
{
    int n = 0;
    BLOCK BLOCK BLOCK BLOCK BLOCK
}

int main(void)
{
    declare();
    return wrong || expected != 0;
}
