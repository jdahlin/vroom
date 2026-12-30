// A constructor with a landing pad for each of 4000 members, each of which leads to the one before
// it: the members made so far are destroyed in reverse order.  The analyses that such a function
// is long for (dying-reloads, demanded-bytes, slots_pack, the sharing of spill slots) once swept
// all of it for each landing pad, and compiling this took 41 s; it takes one.
//% flags -fexceptions
extern "C" int printf(const char *, ...);

static int made, destroyed, out_of_order, throws_at;

struct Member {
    int number;

    __attribute__((noinline)) Member()
    {
        if (made == throws_at)
            throw made;
        number = made++;
    }
    __attribute__((noinline)) ~Member()
    {
        destroyed++;
        if (number != --made)
            out_of_order++;
    }
};

#define TEN(m) Member m##0, m##1, m##2, m##3, m##4, m##5, m##6, m##7, m##8, m##9;
#define HUNDRED(m) TEN(m##0) TEN(m##1) TEN(m##2) TEN(m##3) TEN(m##4) \
    TEN(m##5) TEN(m##6) TEN(m##7) TEN(m##8) TEN(m##9)
#define THOUSAND(m) HUNDRED(m##0) HUNDRED(m##1) HUNDRED(m##2) HUNDRED(m##3) HUNDRED(m##4) \
    HUNDRED(m##5) HUNDRED(m##6) HUNDRED(m##7) HUNDRED(m##8) HUNDRED(m##9)

struct Many {
    THOUSAND(a)
    THOUSAND(b)
    THOUSAND(c)
    THOUSAND(d)

    Many();
};

Many::Many() {}

int main()
{
    const int places[] = {0, 1, 2, 1999, 3999, 4000};

    for (int place : places) {
        int caught = -1;

        made = destroyed = 0;
        throws_at = place;
        try {
            Many many;
        } catch (int number) {
            caught = number;
        }
        if (made || out_of_order || destroyed != place ||
            caught != (place < 4000 ? place : -1)) {
            printf("throwing at %d: %d left, %d destroyed, %d out of order\n",
                   place, made, destroyed, out_of_order);
            return 1;
        }
    }
    return 0;
}
