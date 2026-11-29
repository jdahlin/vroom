// [over.load]/2, [over.match.best]: constructors that differ only in a
// trailing requires-clause overload; the more constrained one is chosen
// where it is satisfied (V8's Tagged<T>(Address)).
extern "C" int printf(const char *, ...);

template <class T> concept big = sizeof(T) > 4;

template <class T> class tagged
{
  public:
    constexpr explicit tagged(long p)
        requires big<T>
        : v(p)
    {
    }

  private:
    constexpr explicit tagged(long p) : v(p + 1) {}

  public:
    static tagged make(long p) { return tagged(p); }
    long v;
};

int main()
{
    printf("%ld %ld\n", tagged<long>::make(1).v, tagged<char>::make(1).v);
}
