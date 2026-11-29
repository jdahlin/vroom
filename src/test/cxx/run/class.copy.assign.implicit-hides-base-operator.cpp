// [class.copy.assign]/2, [class.member.lookup]/4: the implicit copy
// assignment operator of a class hides its base's operator=, even a CRTP
// base's operator=(Derived) (v8::base::TimeTicks, assigned in a union).
static int base_assigned;

template <class T> struct Base {
    long us = 0;
    T &operator=(T other)
    {
        base_assigned++;
        us = other.us + 100;
        return *static_cast<T *>(this);
    }
};

struct Ticks : Base<Ticks> {
    int extra = 0;
};
struct Delta {
    long d = 0;
};

struct Timer {
    union {
        Ticks start;
        Delta paused;
    };
    Timer() : start() {}
};

int main()
{
    Timer timer;
    Ticks t;
    t.us = 5;
    t.extra = 7;
    timer.start = t;
    // the implicit operator assigns the base by Base's operator=(const Base&),
    // never by operator=(Ticks)
    return (timer.start.us - 5) + (timer.start.extra - 7) + base_assigned;
}
