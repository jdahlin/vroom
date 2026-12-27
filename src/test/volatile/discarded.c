/* A discarded volatile object is read in C too, whole records and complex values among them (6.3.2.1p2,
   6.7.3p7), and a copy of one into an object nothing reads (what is stored into it is no access of a volatile object). */
struct S { long n; };
struct L { long n, m; int i; };
struct P { long a, b; };
extern volatile struct S vs;
extern volatile _Complex double vc;
/* ld 1 st 0 */ void member(volatile struct S *s) { s->n; }
/* ld 1 st 0 */ void to_void(volatile struct S *s) { (void)s->n; }
/* ld 1 st 0 */ void record(void) { vs; }
/* ld 1 st 0 */ void record_to_void(volatile struct S *s) { (void)*s; }
/* ld 1 st 0 */ int record_in_comma(int i) { return vs, i; }
/* ld 1 st 0 */ void record_step(void) { int more = 1; for (; more; vs) more = 0; }
/* ld 3 st 0 */ void larger(volatile struct L *s) { *s; }
/* ld 2 st 0 */ void complex_value(void) { vc; }
/* ld 3 st 0 */ void copied(volatile struct L *s) { struct L x; x = *s; }
/* ld 3 st 3 */ void copy(volatile struct L *s, volatile struct L *t) { *s = *t; }
/* ld 0 st 2 */ void stored_twice(volatile struct S *s, struct S a, struct S b) { *s = a; *s = b; }
/* ld 0 st 4 */ void pair_stored_twice(volatile struct P *s, struct P a, struct P b) { *s = a; *s = b; }
/* ld 2 st 0 */ long read_twice(volatile struct S *s) { struct S a = *s, b = *s; return a.n + b.n; }
/* ld 2 st 0 */ void unused(volatile struct P *s) { struct P x = *s; }
/* ld 2 st 0 */ void in_comma(int c, volatile struct P *s) { c, *s; }
/* ld 2 st 0 */ void comma_to_void(int c, volatile struct P *s) { (void)(c, *s); }
/* ld 2 st 0 */ void in_statement_expression(volatile struct P *s) { ({ *s; }); }
/* ld 2 st 0 */ void chosen(int c, volatile struct P *s, volatile struct P *t) { c ? *s : *t; }
/* (two on each path) */
/* ld 4 st 0 */ void complex_chosen(int c, volatile _Complex double *s, volatile _Complex double *t) { c ? *s : *t; }
static long first(struct P p) { return p.a; }
/* ld 2 st 0 */ long argument(volatile struct P *s) { return first(*s); }
/* ld 2 st 0 */ struct P returned(volatile struct P *s) { return *s; }
typedef int V __attribute__((vector_size(16)));
/* ld 2 st 0 */ void vector(volatile V *s) { *s; }
/* ld 4 st 0 */ V vector_twice(volatile V *s) { return *s + *s; }
/* ld 0 st 4 */ void vector_stores(volatile V *s, V a, V b) { *s = a; *s = b; }
