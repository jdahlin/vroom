/* [class.mfct]/1: "A member function may be defined ([dcl.fct.def]) in its class definition, in which case it is an
   inline ([dcl.inline]) member function if it is attached to the global module": an explicit specialization too, so that
   two units that include the class link; one that is declared there alone, or defined outside, is not */
struct Reader {
    template <class T> int read(T) const { return 1; }
    template <> int read(char) const { return 2; }
    template <> int read(short) const;
    template <class T> static int count(T) { return 3; }
    template <> int count<char>(char) { return 4; }
    template <class T> Reader(T) : made(5) {}
    template <> Reader(char) : made(6) {}
    int made;
};
template <> int Reader::read(short) const
{
    return 7;
}
template <> int Reader::read(long) const
{
    return 8;
}
template <class U> struct Generic {
    template <class T> int read(T) const { return 9; }
    template <> int read(char) const { return 10; }
};
int main()
{
    Reader reader('a');
    Generic<int> generic;
    if (reader.made != 6 || reader.read('a') != 2 || reader.read(short(1)) != 7 || reader.read(1L) != 8 ||
        reader.read(1) != 1)
        return 1;
    if (Reader::count('a') != 4 || Reader::count(1) != 3)
        return 2;
    return generic.read('a') != 10 || generic.read(1) != 9;
}
