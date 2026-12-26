/* A volatile record too large for loads and stores is copied by memcpy all the same, twice when it is
 * copied twice.
 *
 * Why: VIR's memcpy had no volatile bit, and a copy that nothing read was removed.
 *
 * TARGET: x86_64-linux-gnu aarch64-linux-gnu
 * LEVEL: -O2
 * TEXT: unread: (movsb|memcpy)
 * TEXT: discarded: (movsb|memcpy)
 */
struct Big {
    long a[200];
};
void unread(volatile struct Big *s)
{
    struct Big x;
    x = *s;
}
void discarded(volatile struct Big *s)
{
    *s;
}
