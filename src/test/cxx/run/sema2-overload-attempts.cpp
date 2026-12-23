/* the attempts of one overload set: a probe that something is viable and the
   choice after it agree on constraints ([expr.new]/18), and each row of the
   conversions is its candidate's, whatever candidates have none between
   ([over.match.viable]/2, [over.match.best]) */
using size_t = decltype(sizeof 0);
namespace std
{
enum class align_val_t : size_t {};
}

alignas(64) unsigned char room[256];
int used;

template <class T> struct alignas(64) Constrained {
    static void *operator new(size_t, std::align_val_t)
        requires(sizeof(T) == 1)
    {
        used = 1;
        return room;
    }
    static void *operator new(size_t)
    {
        used = 2;
        return room;
    }
};

struct Tag {
};
struct alignas(64) Placed {
    static void *operator new(size_t, std::align_val_t, int)
    {
        used = 3;
        return room;
    }
    static void *operator new(size_t, Tag)
    {
        used = 4;
        return room;
    }
};

/* the row of a candidate with too few or too many parameters is no one's */
int f(int, int)
{
    return 1;
}
int f(int)
{
    return 2;
}
int f(void *)
{
    return 3;
}
template <class T>
int f(T)
    requires(sizeof(T) == 1)
{
    return 4;
}
int f(short)
{
    return 5;
}
int f(long, int = 0)
{
    return 6;
}
int f(...)
{
    return 9;
}

/* rows without a conversion */
template <class T = int> int none()
{
    return 11;
}
int none(int)
{
    return 12;
}
int none()
{
    return 7;
}

/* a surrogate call, after a probe ([over.call.object]/2) */
using One = int (*)(short);
struct Surrogate {
    operator One() const
    {
        return f;
    }
};

/* a reversed candidate among others */
struct Left {
};
struct Right {
    bool operator==(const Left &) const
    {
        return true;
    }
    bool operator==(int) const
    {
        return false;
    }
};

int main()
{
    (void)new Constrained<int>;
    if (used != 2)
        return 1;
    (void)new Constrained<char>;
    if (used != 1)
        return 2;
    (void)new (1) Placed;
    if (used != 3)
        return 3;
    (void)new (Tag{}) Placed;
    if (used != 4)
        return 4;
    short s = 0;
    if (f(s) != 5 || f(1) != 2 || f('a') != 4 || f(1l) != 6 || none() != 7)
        return 5;
    if (f(&s) != 3 || f(1, 2) != 1 || f(1, 2, 3) != 9 || f(1.0f, 2, 3, 4) != 9)
        return 6;
    if (Surrogate()(s) != 5)
        return 7;
    if (!(Left() == Right()) || Right() == 1)
        return 8;
    return 0;
}
