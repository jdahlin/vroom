struct alignas(16) Details {
    long value;
    char more[40];
};
struct Process {
    static const Details none;
    static const Details heap;
    static int fatal(const Details &details = none);
};
const Details Process::none{3, {}};
const Details Process::heap{40000, {}};
int value(const Details &details)
{
    return static_cast<int>(details.value);
}
int Process::fatal(const Details &details)
{
    return value(details);
}
