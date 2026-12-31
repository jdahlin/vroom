/* vcc-flags: -std=gnu23 */
/* C2y's delimited and octal forms and clang's \N{}, the encodings, and the
   types and values of the constants */
_Static_assert('\x{41}' == 'A' && '\o{101}' == 'A' && '\u{41}' == 'A');
_Static_assert('\N{LATIN SMALL LETTER A}' == 'a');
_Static_assert(L'\N{GREEK SMALL LETTER ALPHA}' == 0x3b1);
_Static_assert(0o17 == 15 && 0O17 == 15 && 1'000 == 1000);
_Static_assert(0x1p-1074 > 0 && 1.0F == 1 && 0x1.8p1L == 3);
_Static_assert(sizeof("\x{41}\u{1F600}") == 6);
_Static_assert(sizeof(u"\U0001F600") == 6 && sizeof(U"\U0001F600") == 8);

int main(void)
{
    const unsigned char *s = (const unsigned char *)"\x{41}\u{e9}é\377";
    static const unsigned char want[] = {0x41, 0xc3, 0xa9, 0xc3, 0xa9, 0xff, 0};
    for (int i = 0; i < 7; i++)
        if (s[i] != want[i])
            return 1;
    if (u"\U0001F600é"[0] != 0xd83d || u"\U0001F600é"[1] != 0xde00 ||
        u"\U0001F600é"[2] != 0xe9 || uR"(\n)"[0] != '\\')
        return 2;
    return 0;
}
