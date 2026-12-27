int own_data = 5; int own_fn(int a) { return a + own_data; } int own2(void) { return 9; } _Thread_local int tl = 3; int bad(int a) { return a; }
