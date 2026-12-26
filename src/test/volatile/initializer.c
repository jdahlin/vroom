/* A volatile object's initializer is stored, whatever reads the object (zeros: vir-shape/volatile-zeros.cpp).
   Words are stored, not elements, as clang's copy of a constant. */
/* ld 0 st 2 frame */ void elements(void) { volatile int x[3] = {1, 2, 3}; }
/* ld 0 st 2 frame */ void elements_in_record(void) { volatile struct { int a[3]; } x = {{1, 2, 3}}; }
/* ld 0 st 3 frame */ void two_dimensions(void) { volatile int x[3][2] = {{1, 2}, {3, 4}, {5, 6}}; }
