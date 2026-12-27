#ifndef ORDERED_A_H
#define ORDERED_A_H
struct Shape;
struct Drawn;
struct Sheet;
struct Length;
struct Area;
struct Sum;
enum class Mode : int;
struct Pen {
    friend struct Ink; // makes no place for Ink
    int width() const;
};
struct Ink {
    int colour() const;
};
int mode_of(Mode);
#endif
