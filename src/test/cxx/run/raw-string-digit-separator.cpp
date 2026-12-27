// [lex.string]/2, [lex.icon]/1: what looks like a quote or a comment in a raw
// string is neither, so a digit separator after it is one.
const char *quote = R"(")";
int thousand = 1'000;
const char *comment = R"x(/* )" ')x";
long mask = 0x8000'0000;
int main()
{
    if (thousand != 1000 || mask != 0x80000000L)
        return 1;
    if (quote[0] != '"' || quote[1] != 0)
        return 2;
    if (comment[0] != '/' || comment[4] != '"' || comment[6] != '\'')
        return 3;
    return 0;
}
