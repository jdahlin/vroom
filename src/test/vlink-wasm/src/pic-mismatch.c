extern _Thread_local int tl; int bad(double, int); int own_fn(int); int k(void) { return tl + bad(2.0, 1) + own_fn(1); }
