/* What a reference or `this` leads to can be read whether the program asks or not: a choice whose one way is loaded
 * is a csel, and a load that only some rounds make is done once in front of the loop.
 *
 * Why: std::string is its own buffer or has the address of one, asked at every access.
 *
 * TARGET: aarch64-linux-gnu
 * LEVEL: -O2
 * FLAGS: -fno-exceptions
 * NO-MATCH: _Z2atRK4Texti: \tb\.|\tt?bn?z
 * MATCH: _Z2atRK4Texti: csel
 * NO-MATCH: _ZNK4Text5firstEv: \tb\.|\tt?bn?z
 * (a pointer may lead nowhere)
 * MATCH: _Z8pointed_PK4Texti: \tt?bn?z|\tb\.
 * (values is loaded in front of the loop, and its test)
 * MATCH: _Z5countRK5Tableii: \tldr\tx\d+, \[x0, #8\](.*\n)*\tcbn?z
 * NO-MATCH: _Z5countRK5Tableii: \tcbn?z(.*\n)*\tldr\tx\d+, \[x\d+, #8\]
 */
struct Text {
    char *data;
    long size;
    unsigned char is_long;
    const char *begin() const
    {
        return is_long ? data : reinterpret_cast<const char *>(this);
    }
    char first() const;
};
struct Table {
    long size;
    int *values;
};
char at(const Text &s, int i)
{
    return s.begin()[i];
}
char Text::first() const
{
    return *begin();
}
char pointed_(const Text *s, int i)
{
    const char *from = reinterpret_cast<const char *>(s);
    if (i & 1)
        from = s->data;
    return from[i];
}
int count(const Table &t, int n, int mask)
{
    int found = 0;
    for (int i = 0; i < n; i++)
        if (i & mask)
            found += t.values[i] == n;
    return found;
}
