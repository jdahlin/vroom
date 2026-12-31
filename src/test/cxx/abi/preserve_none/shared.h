/* clang's preserve_none in C++: functions, members, a virtual function behind a thunk */
#define NONE __attribute__((preserve_none))
struct First {
    long f = 1;
    virtual ~First() = default;
    NONE virtual long name(long a, short b) = 0;
};
struct Second {
    long s = 2;
    virtual ~Second() = default;
    NONE virtual long other(long a, char b) = 0;
};
struct Both : First, Second {
    long own = 3;
    NONE long name(long a, short b) override;
    NONE long other(long a, char b) override;
    NONE long plain(long a, long b) const;
};
typedef NONE long (*Function)(long, long);
typedef NONE long (Both::*Member)(long, long) const;
NONE long added(long a, long b);
