/* [basic.start.dynamic], [basic.stc.thread]: the code around dynamic
 * initialization on Apple's arm64: arrays of objects are destroyed by a
 * function given to __cxa_atexit, and a variable of the unit's own goes
 * through its wrapper as another unit's does.
 *
 * TARGET: arm64-apple-macos
 * LEVEL: -O0
 * FLAGS: -std=c++20 -fvir-verify
 * MATCH: ___cxx_global_array_dtor: \tbl\t__ZN7CountedD1Ev\n
 * MATCH: __Z4readv: \tbl\t__ZTW5local\n(?:.*\n)*?\tbl\t__ZTW5other\n
 */
int make();
int global = make();
thread_local int local = make();
extern thread_local int other;

int read() { return local + other; }

struct Counted {
    Counted();
    ~Counted();
};
Counted counted[3];
int &bound = global;
