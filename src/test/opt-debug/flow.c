int debug_flow(int x) {
    goto live;
#line 100
    x += 11111;
#line 200
live:
    x ^= 22222;
    goto done;
#line 300
done:
    return x + 33333;
}
int debug_after(int x) {
    goto next;
#line 500
next:
    return x + 44444;
}
long debug_copies(long *p, long x) {
#line 700
    p[0] = x;
#line 710
    p[1] = x + 55555;
    p[2] = x + 3;
    return p[0];
}
int debug_dead_result(int x) {
#line 800
    unsigned zero = (x * 13u) & 0u;
#line 810
    return zero + x + 66666;
}
int debug_unused_init(int x) {
#line 900
    int dead = x * 13 + 7;
#line 910
    return x + 77777;
}
