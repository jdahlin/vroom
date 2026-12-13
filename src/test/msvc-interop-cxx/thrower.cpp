/* thrown by vcc, caught by cl.exe's code (doc/PLAN-msvc.md EW1) */
struct Point { int x; double y; };
enum Color { Red, Green };
void throw_int() { throw 42; }
void throw_point() { throw Point{7, 2.5}; }
void throw_color() { throw Green; }
void throw_double() { throw 1.5; }
