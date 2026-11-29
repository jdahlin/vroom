/* [class.union.anon]/1, /3: an anonymous union declared in a block (an
   unnamed automatic object), in a namespace (static, or in an unnamed
   namespace) and as a member of a class, its member names those of the
   enclosing scope */

static union {
    int word;
    float real;
};

namespace {
union {
    long wide;
    char bytes[8];
};
}

namespace n {
static union {
    unsigned u;
    short halves[2];
};
}

struct Holder {
    int tag;
    union {
        unsigned bits;
        float value;
    };
};

/* type punning through a block-scope anonymous union, as libc++abi's
   FloatLiteralImpl::printLeft does */
static unsigned float_bits(float f)
{
    union {
        float value;
        unsigned bits;
    };
    value = f;
    return bits;
}

static int bytes_of(double d)
{
    union {
        double value;
        char buf[sizeof(double)];
    };
    value = d;
    int sum = 0;
    for (unsigned i = 0; i < sizeof buf; i++)
        sum += (unsigned char)buf[i];
    return sum;
}

int main()
{
    int bad = 0;
    word = 0x3f800000;
    if (real != 1.0f)
        bad |= 1;
    wide = 0x0102;
    if (bytes[0] != 2 || bytes[1] != 1)
        bad |= 2;
    n::u = 0x00020001;
    if (n::halves[0] != 1 || n::halves[1] != 2)
        bad |= 4;
    if (float_bits(1.0f) != 0x3f800000u)
        bad |= 8;
    if (bytes_of(1.0) != 0xf0 + 0x3f)
        bad |= 16;
    Holder h;
    h.tag = 1;
    h.value = 2.0f;
    if (h.bits != 0x40000000u)
        bad |= 32;
    {
        union {
            int a;
            char b;
        };
        a = 0x141;
        if (b != 0x41)
            bad |= 64;
    }
    return bad;
}
