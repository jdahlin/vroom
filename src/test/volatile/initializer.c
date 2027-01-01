/* A volatile object's initializer is stored, whatever reads the object (zeros: vir-shape/volatile-zeros.cpp).
   Words are stored, not elements, as clang's copy of a constant. */
/* ld 0 st 2 frame */ void elements(void) { volatile int x[3] = {1, 2, 3}; }
/* ld 0 st 2 frame */ void elements_in_record(void) { volatile struct { int a[3]; } x = {{1, 2, 3}}; }
/* ld 0 st 3 frame */ void two_dimensions(void) { volatile int x[3][2] = {{1, 2}, {3, 4}, {5, 6}}; }
/* A volatile member of an object that is not: its own store is kept. */
volatile int source;
struct Word { volatile int a; int b; };
struct Bits { volatile int a : 3; int b; };
/* ld 1 st 1 frame */ int member(void) { struct Word s = {source, 2}; return s.b; }
/* ld 2 st 2 frame */ int bit_field_member(void) { struct Bits s = {source, 2}; return s.b; }
