/* 128-bit division and conversions are calls. */
int main(int count, char **words)
{
    (void)words;
    unsigned __int128 big = (unsigned __int128)count << 100;
    __int128 negative = -(__int128)big;
    volatile double shown = (double)big;
    int right = big / 7 * 7 + big % 7 == big && negative / 3 == -(__int128)(big / 3);
    return right && (unsigned __int128)shown == big ? 0 : 1;
}
