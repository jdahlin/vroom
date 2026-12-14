/* [intro.object]/8 and the psABI: an empty class has no value; x86-64 passes
   and returns it in no register and no stack slot (a struct of empty classes
   too), arm64 Linux as one byte */
struct Empty {};
struct Matcher : Empty {
    bool operator()(int a, int b) const
    {
        return a == b;
    }
};
struct Pair_of_empty {
    Empty first;
    Matcher second;
};
struct Empty_then_float {
    Empty empty;
    float value;
};
struct Double_then_empty {
    double value;
    Empty empty;
};
struct With_empty_base : Matcher {
    long value;
};
struct Overlapping {
    double value;
    [[no_unique_address]] Empty empty;
};
struct Empty_then_pointer {
    Empty empty;
    const long *value;
};
struct Many_empty {
    Empty elements[20];
};

void takes_empty(void *self, unsigned capacity, Matcher match, void *zone,
                 Empty empty, int x, Pair_of_empty pair, int y);
long takes_stack(long a, long b, long c, long d, long e, long f, Empty g,
                 long h, Matcher i, long j);
float takes_mixed(Empty_then_float a, Double_then_empty b, With_empty_base c,
                  Overlapping d, double e);
long takes_many(long a, Many_empty b, long c);
long takes_leading(Empty_then_pointer a, long b);
Empty_then_pointer makes_leading(const long *value);
Empty makes_empty(int *count);
Double_then_empty makes_double(double value);

void calls_back();
void callee_takes_empty(Matcher match, int x);
