/* _Countof takes a complete array */
//% flags -std=gnu17 -pedantic
struct s { int m; };
extern int unknown[];
int *pointer, array[3];
unsigned long e1 = _Countof(unknown);
unsigned long e2 = _Countof(pointer);
unsigned long e3 = _Countof(int);
unsigned long e4 = _Countof(struct s);
unsigned long e5 = _Countof(int[]);
unsigned long e6(int x[3]) { return _Countof(x); }
unsigned long e7(void) { return _Countof(e7); }
