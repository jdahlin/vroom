/* A discarded volatile object is read in C too, whole records and complex values among them (6.3.2.1p2,
   6.7.3p7), and a copy of one into an object nothing reads. */
struct S { long n; };
struct L { long n, m; int i; };
extern volatile struct S vs;
extern volatile _Complex double vc;
/* ld 1 st 0 */ void member(volatile struct S *s) { s->n; }
/* ld 1 st 0 */ void to_void(volatile struct S *s) { (void)s->n; }
/* ld 1 st 1 */ void record(void) { vs; }
/* ld 1 st 1 */ void record_to_void(volatile struct S *s) { (void)*s; }
/* ld 1 st 1 */ int record_in_comma(int i) { return vs, i; }
/* ld 1 st 1 */ void record_step(void) { int more = 1; for (; more; vs) more = 0; }
/* ld 3 st 3 */ void larger(volatile struct L *s) { *s; }
/* ld 2 st 2 */ void complex_value(void) { vc; }
/* ld 3 st 3 */ void copied(volatile struct L *s) { struct L x; x = *s; }
/* ld 3 st 3 */ void copy(volatile struct L *s, volatile struct L *t) { *s = *t; }
