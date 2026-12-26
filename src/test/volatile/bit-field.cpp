/* Volatile bit-fields built straight to VIR (-fvir-cxx=only): the accesses
   clang makes, one for one. */
struct Bits {
    char c;
    volatile int x : 12;
    volatile unsigned y : 4;
};
struct Whole {
    volatile int a : 32;
};
struct List {
    volatile int a : 3;
};
extern "C" {
/* ld 1 st 0 */ int read_field(Bits *s) { return s->x; }
/* ld 1 st 1 */ void write_field(Bits *s, int v) { s->x = v; }
/* ld 2 st 1 */ void add_field(Bits *s, int v) { s->y += v; }
/* ld 2 st 1 */ void step_field(Bits *s) { ++s->y; }
/* ld 0 st 1 */ void write_whole(Whole *s, int v) { s->a = v; }
/* ld 1 st 1 frame */ void list_field(int v) { List s = {v}; }
}
