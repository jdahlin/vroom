// [dcl.typedef]/2, [basic.lookup.qual]/1: a typedef-name declared together with its class, as C headers do, names the
// class's members, so (Name::member) is known to be a type or an expression (FreeType's FT_ColorStop in Skia).

typedef struct Stop_ {
    short offset;
    int color;
    static int count;
    typedef long Wide;
} Stop;
int Stop::count = 6;

typedef struct {
    char first[5];
    enum { limit = 7 };
} Unnamed;

using Alias = struct Inner_ {
    double value;
};

struct Base {
    char inherited[9];
};
typedef struct Derived_ : Base {
} Derived;

typedef union Either_ {
    char small;
    long large;
} Either, *EitherPointer;

typedef enum { level = 7 } Level;
typedef enum class Scoped_ { one = 1, two } Scoped;
using Aliased = enum Other_ { third = 3 };

constexpr float shift = sizeof(Stop::offset) == sizeof(short) ? 1 << 14 : 1 << 16;

int main() {
    if (shift != 16384 || sizeof(Stop::Wide) != sizeof(long))
        return 1;
    if ((Stop::count) * 2 != 12 || (Stop::Wide)3.5 != 3)
        return 2;
    if (sizeof(Unnamed::first) != 5 || (Unnamed::limit) - 1 != 6)
        return 3;
    if (sizeof(Alias::value) != sizeof(double) || sizeof(Derived::inherited) != 9)
        return 4;
    Either either;
    EitherPointer pointer = &either;
    pointer->large = 8;
    if (sizeof(Either::small) != 1 || either.large != 8)
        return 5;
    if ((Level::level) - 1 != 6 || (Scoped::two) != Scoped_::two || (Aliased::third) * 2 != 6)
        return 7;
    typedef struct {
        char member[3];
    } Local;
    return sizeof(Local::member) != 3;
}
