/* [class.copy.assign]/2, [class.member.lookup]: the implicit copy assignment
   operator of a class hides a base's operator=, here a CRTP base's taking
   the derived class by value (V8's base::TimeBase) */
extern "C" int printf(const char *, ...);

template <class Time> struct Base {
    Time &operator=(Time other)
    {
        value = other.value + 100;
        return *static_cast<Time *>(this);
    }
    int value = 0;
};

struct Delta : Base<Delta> {
};

struct Holder {
    union {
        Delta ticks;
        Delta paused;
    };
    Holder() : ticks() {}
    void set(Delta d) { paused = d; }
};

struct Number {
    Number &operator=(int n)
    {
        value = n;
        return *this;
    }
    int value = 0;
};

struct Using : Number {
    using Number::operator=;
};

int main()
{
    Delta a, b;
    b.value = 7;
    a = b;
    Holder h;
    h.set(b);
    Using u;
    u = 3;
    printf("%d %d %d\n", a.value, h.ticks.value, u.value);
    return 0;
}
