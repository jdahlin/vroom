/* cxx-run-requires: os!=windows */
/* [abi:class-types]: the sizes of classes with virtual bases in the Itanium
   ABI.  (Microsoft's layout, with its vbptr and vtordisp, is not written:
   TODO.md) */
struct Stream {
    virtual ~Stream() {}
    int flags;
};
struct Filled : Stream {
    char fill;
    int tied;
};
struct In : virtual Filled {
    int count;
};
struct Out : virtual Filled {
    long written;
};
struct Both : In, Out {
    int own;
};
struct Plain {
    int x;
};
struct HasPlain : virtual Plain {
    int y;
};
struct Two : virtual Plain, HasPlain {
    int z;
};
int main()
{
    if (sizeof(In) != 40 || sizeof(Out) != 40 || sizeof(Both) != 64)
        return 1;
    return sizeof(HasPlain) != 16 || sizeof(Two) != 24;
}
