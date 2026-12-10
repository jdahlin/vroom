/* [abi:calls] SysV 3.2.3: a class with an x87 long double is an argument in
   memory, and a result through the caller's memory when it is larger than the
   long double alone */
struct Flagged {
    long double value;
    bool flipped;
    Flagged operator!() const { return {value, !flipped}; }
};
static long double take(Flagged f, int k)
{
    if (f.flipped)
        return -f.value + k;
    return f.value + k;
}
int main()
{
    Flagged f{2.5L, false};
    Flagged g = !f;
    if (take(f, 1) != 3.5L)
        return 1;
    if (take(g, 1) != -1.5L)
        return 2;
    if (take(!g, 2) != 4.5L)
        return 3;
    return 0;
}
