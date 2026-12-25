/* cxx-run-flags: -std=c++20 -fsema2 */
/* [lex.charset]/2, [lex.name]: an identifier's characters by their names and
   numbers, and as themselves, are one identifier; also one pasted together */
int \N{LATIN SMALL LETTER E WITH ACUTE}t\u{e9} = 3;
int m\N{GREEK SMALL LETTER ALPHA}x(int \u03b1)
{
    return α * 2;
}
#define paste(a, b) a##b
int paste(x, \N{LATIN SMALL LETTER E WITH ACUTE}) = 5;

int main()
{
    if (été != 3 || mαx(4) != 8 || xé != 5)
        return 1;
    return 0;
}
