/* `&other != this` where other is a local whose address nothing keeps: the pointer it is compared
 * with came from elsewhere, so they differ.  The compare alone kept the local in memory: tramp3d
 * wrote every vector it computed to the stack and copied it from there.
 *
 * TARGET: x86_64-linux-gnu
 * WITHOUT: _Z5scaleP6VectorPKS_i: call
 * NO-TEXT: _Z5scaleP6VectorPKS_i: \(%rsp
 */
struct Vector {
    double at[3];
    Vector &operator=(const Vector &other)
    {
        if (&other != this) {
            at[0] = other.at[0];
            at[1] = other.at[1];
            at[2] = other.at[2];
        }
        return *this;
    }
};
void scale(Vector *to, const Vector *from, int count)
{
    for (int i = 0; i < count; i++) {
        Vector made;
        made.at[0] = from[i].at[0] * 2;
        made.at[1] = from[i].at[1] * 2;
        made.at[2] = from[i].at[2] * 2;
        to[i] = made;
    }
}
