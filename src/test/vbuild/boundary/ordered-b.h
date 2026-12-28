#ifndef ORDERED_B_H
#define ORDERED_B_H
enum class Mode : int;
struct Sheet {
    int size() const;
};
struct Drawn {
    int lines() const;
};
struct Ink;
struct Pen;
struct Base {
};
struct Shape : Base {
};
struct Length {
    operator int() const;
};
struct Area {
    Area(int);
};
struct Sum {
    int operator+(int) const;
};
#endif
