// [over.best.ics]/6, [over.ics.rank]/4.4: a candidate whose parameter is an
// ambiguous base of the argument's class has a derived-to-base Conversion all
// the same, which the conversion to a more derived base beats (abseil's
// civil_time tags, which derive twice from cctz's).
struct second_tag {};
struct minute_tag : second_tag {};
struct hour_tag : minute_tag {};

struct a_second : second_tag {};
struct a_minute : a_second, minute_tag {};
struct a_hour : a_minute, hour_tag {};

static int step(second_tag, int) { return 1; }
static int step(minute_tag, int) { return 2; }
static int step(hour_tag, int) { return 3; }

static int by_reference(const second_tag &) { return 1; }
static int by_reference(const hour_tag &) { return 3; }

static int by_pointer(const second_tag *) { return 1; }
static int by_pointer(const hour_tag *) { return 3; }

template <class T> static int stepped() { return step(T{}, 0); }

int main()
{
    a_hour h;
    return (stepped<a_hour>() - 3) + (by_reference(h) - 3) +
           (by_pointer(&h) - 3);
}
