// Two floats carried round a loop as lanes, loaded where nothing writes them any more: behind the
// store in front of the loads, and behind the step of their address.
extern "C" int printf(const char *, ...);
#define N __attribute__((noinline))

N void pair_behind_store(const int *stop, float *o, const float *z, float *r)
{
    float px = 0, py = 0, mx = 1, my = 1, s = 0;
    while (*stop++) {
        mx = (mx + px * 2.0f) * 3.0f - px;
        my = (my + py * 2.0f) * 3.0f - py;
        *o++ = 5;
        float nx = z[0], ny = z[1];
        s += nx * ny;
        px = nx;
        py = ny;
    }
    r[0] = mx;
    r[1] = my;
    r[2] = s;
}

N void pair_address_late(const int *stop, const int *q, float *o, const float *z0, float *r)
{
    float px = 0, py = 0, mx = 1, my = 1, s = 0;
    while (*stop++) {
        mx = (mx + px * 2.0f) * 3.0f - px;
        my = (my + py * 2.0f) * 3.0f - py;
        *o++ = 5;
        q += 2;
        const float *z = z0 + q[0] * 2;
        float nx = z[0], ny = z[1];
        s += nx * ny;
        px = nx;
        py = ny;
    }
    r[0] = mx;
    r[1] = my;
    r[2] = s;
}

int main()
{
    int stop[] = {1, 1, 1, 1, 0}, q[] = {0, 0, 0, 0, 1, 0, 2, 0, 1, 0};
    float b[] = {1, 2, 3, 4, 5, 6, 7, 8}, c[] = {1, 2, 3, 4, 5, 6, 7, 8}, r[3];
    pair_behind_store(stop, b, b + 2, r);
    printf("%g %g %g\n", r[0], r[1], r[2]);
    pair_address_late(stop, q, c, c + 2, r);
    printf("%g %g %g\n", r[0], r[1], r[2]);
}
