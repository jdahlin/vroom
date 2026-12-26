/* A volatile object's initializer is stored, whatever reads the object (initializer.c), but not a second
   time what a constructor made: it is not volatile until the constructor ends ([class.ctor]/5). */
struct C { long a; C(); };
extern "C" {
/* ld 0 st 2 frame */ void elements_in_record() { volatile struct { int a[3]; } x = {{1, 2, 3}}; }
/* ld 0 st 3 frame */ void elements() { volatile int x[3] = {1, 2, 3}; }
/* ld 0 st 4 frame */ void two_dimensions() { volatile int x[2][2] = {{1, 2}, {3, 4}}; }
/* ld 1 st 1 frame */ void string() { volatile char x[] = "abcdefg"; }
/* ld 0 st 0 frame */ void constructed() { volatile C x; }
}
