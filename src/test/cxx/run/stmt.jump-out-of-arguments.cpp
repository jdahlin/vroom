// [stmt.jump]/2: a jump out of a call's arguments destroys those already made, also of a class that the
// function called destroys (one that is trivial_abi, or any with Microsoft's ABI): it is not called.
extern "C" int printf(const char *, ...);

struct __attribute__((trivial_abi)) Loud {
    char name;
    Loud(char name) : name(name) { printf("%c ", name); }
    Loud(const Loud &other) : name(other.name) { printf("copy "); }
    ~Loud() { printf("~%c ", name); }
};

[[gnu::noinline]] int take(Loud, int value) { return value; }

[[gnu::noinline]] int by_goto(int way)
{
    take(Loud('a'), (Loud('t'), ({
                         if (way == 1)
                             goto out;
                         3;
                     })));
    printf("called ");
out:
    printf("out ");
    return way;
}

[[gnu::noinline]] int by_return(int way)
{
    Loud local('l');
    return take(Loud('a'), take(Loud('b'), ({
                                    if (way == 1)
                                        return 10;
                                    3;
                                })));
}

[[gnu::noinline]] int by_loop(int count)
{
    int sum = 0;
    for (int i = 0; i < count; i++)
        sum += take(Loud('a'), ({
                        if (i == 1)
                            continue;
                        if (i == 3)
                            break;
                        i;
                    }));
    return sum;
}

int main()
{
    for (int way = 0; way < 2; way++) {
        by_goto(way);
        printf("|\n");
        int result = by_return(way);
        printf("%d |\n", result);
    }
    int sum = by_loop(6);
    printf("%d |\n", sum);
}
