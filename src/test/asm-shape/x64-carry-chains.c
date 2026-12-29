/* A number of several words is added with the carry of the word before in the flags: adc, not a setb, an
 * extension and an or for each word.
 *
 * Why: bignum of the speed suite (and every multi-word sum, __int128 too) made each carry a number and
 * added it: 11 instructions a word, now 3.
 *
 * TARGET: x86_64-linux-gnu
 * WITH: add4: adcq
 * WITHOUT: add4: setb|orl
 * WITH: sub2: sbbq
 * WITHOUT: sub2: setb
 * WITH: wide: adcq
 * WITHOUT: wide: setb
 * WITH: wide_less: sbbq
 * WITHOUT: wide_less: setb
 * WITH: many: adcq
 * WITH: many: btl
 * WITHOUT: many: orl
 */
typedef unsigned long word;

void add4(word *r, const word *a, const word *b)
{
    word carry = 0;
    for (int i = 0; i < 4; i++) {
        word sum = a[i] + b[i], total = sum + carry;
        carry = (sum < a[i]) | (total < sum);
        r[i] = total;
    }
}

void sub2(word *r, const word *a, const word *b)
{
    word low = a[0] - b[0], borrow = a[0] < b[0];
    r[0] = low;
    r[1] = a[1] - b[1] - borrow;
}

unsigned __int128 wide(unsigned __int128 a, unsigned __int128 b)
{
    return a + b;
}

unsigned __int128 wide_less(unsigned __int128 a, unsigned __int128 b)
{
    return a - b;
}

word many(word *r, const word *a, const word *b, long n)
{
    word carry = 0;
    for (long i = 0; i < n; i++) {
        word sum = a[i] + b[i], total = sum + carry;
        carry = (sum < a[i]) | (total < sum);
        r[i] = total;
    }
    return carry;
}
