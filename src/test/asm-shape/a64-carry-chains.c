/* Numbers of more than one word are added with the carry of the word before still in the flags.
 *
 * TARGET: aarch64-linux-gnu
 * LEVEL: -O2
 * COUNT: sum: \tadcs: 2
 * COUNT: sum: \tadc\t: 1
 * NO-MATCH: sum: \tcsinc|\tsubs\twzr
 * COUNT: difference: \tsbcs: 2
 * COUNT: difference: \tsbc\t: 1
 * NO-MATCH: difference: \tcsinc|\tsubs\twzr
 * MATCH: borrow_added: \tsubs(?:.|\n)*\tcsinc\tw\d+, wzr, wzr, hs\n\tsubs\twzr, w\d+, #1\n\tadcs
 * MATCH: wide: \tadds.*\n\tadc
 */
typedef unsigned long long Word;

void sum(Word *r, const Word *a, const Word *b)
{
    Word carry = 0;

    for (int i = 0; i < 4; i++) {
        Word s = a[i] + b[i], t = s + carry;
        carry = (s < a[i]) | (t < s);
        r[i] = t;
    }
}

void difference(Word *r, const Word *a, const Word *b)
{
    Word borrow = 0;

    for (int i = 0; i < 4; i++) {
        Word s = a[i] - b[i], t = s - borrow;
        borrow = (a[i] < b[i]) | (s < borrow);
        r[i] = t;
    }
}

/* (C is "no borrow" behind subs: the carry is made again) */
Word borrow_added(Word a, Word b, Word c, Word d, Word *out)
{
    Word low = a - b, borrow = a < b;
    Word s = c + d, t = s + borrow;

    out[0] = low;
    out[1] = t;
    return (s < c) | (t < s);
}

unsigned __int128 wide(unsigned __int128 a, unsigned __int128 b)
{
    return a + b;
}
