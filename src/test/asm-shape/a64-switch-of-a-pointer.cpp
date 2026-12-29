/* A switch over the bits of a pointer: the lowering reads the pointer itself, whose cases are still those of a
 * 64-bit number.
 *
 * Why: read as a 32-bit switch, the cases' blocks were not successors: x86-64 left them out and arm64 refused the
 * function.
 *
 * TARGET: aarch64-linux-gnu
 * FLAGS: -std=c++20
 * MATCH: _Z5checkv: _Z4fourv
 */
struct Object;
int one(), two(), three(), four();
Object *field();
int check()
{
    switch (reinterpret_cast<unsigned long>(field())) {
    case 0:
        return one();
    case 1:
        return two() + 1;
    case 2:
        return three() + 2;
    case 3:
        return four() + 3;
    default:
        return -1;
    }
}
