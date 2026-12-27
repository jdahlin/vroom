/* A loop with a constant first value and bound, whose counter one way round steps as a byte or a
   short and another as an int: how many rounds there are depends on the way taken. */
static char text[1024];

/* the narrow step is the first latch: 254, 255, 0, 1, ... 257 */
__attribute__((noinline)) static int narrow_first(const char *s)
{
    int i = 254, n = 0;
    while (i != 257) {
        n++;
        if (s[n & 1023] == 'a') {
            i = (unsigned char)(i + 1);
            continue;
        }
        if (s[n & 1023] == 'b')
            return -n;
        i = i + 1;
    }
    return n;
}

/* the narrow step is the last */
__attribute__((noinline)) static int narrow_last(const char *s)
{
    int i = 254, n = 0;
    while (i != 257) {
        n++;
        if (s[n & 1023] != 'a') {
            if (s[n & 1023] == 'b')
                return -n;
            i = i + 1;
            continue;
        }
        i = (unsigned char)(i + 1);
    }
    return n;
}

/* two narrow steps, one of them signed: 126, 127, 128, -127, 130, ... 129 */
__attribute__((noinline)) static int signed_first(const char *s)
{
    int i = 126, n = 0;
    while (i != 129) {
        n++;
        if (s[n & 1023] == 'a') {
            i = (signed char)(i + 1);
            continue;
        }
        if (s[n & 1023] == 'b')
            return -n;
        i = (unsigned char)(i + 1);
    }
    return n;
}
__attribute__((noinline)) static int signed_last(const char *s)
{
    int i = 126, n = 0;
    while (i != 129) {
        n++;
        if (s[n & 1023] != 'a') {
            if (s[n & 1023] == 'b')
                return -n;
            i = (unsigned char)(i + 1);
            continue;
        }
        i = (signed char)(i + 1);
    }
    return n;
}

int main(void)
{
    /* every step is of an int */
    if (narrow_first(text) != 3 || narrow_last(text) != 3 ||
        signed_first(text) != 3 || signed_last(text) != 3)
        return 1;
    text[2] = 'a'; /* the second is not: 255 -> 0 */
    if (narrow_first(text) != 259)
        return 2;
    if (narrow_last(text) != 259)
        return 3;
    text[2] = 0;
    text[3] = 'a'; /* the third is signed: 128 -> -127 */
    if (signed_first(text) != 259)
        return 4;
    if (signed_last(text) != 259)
        return 5;
    text[3] = 0;
    text[2] = 'b';
    if (narrow_first(text) != -2 || narrow_last(text) != -2)
        return 6;
    return 0;
}
