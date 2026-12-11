/* [ext:clang_ext_vector_type] v.x: one element of an ext_vector_type
   vector by its name (x y z w, r g b a, s0 ... sF), an lvalue of an
   lvalue vector, a value of a prvalue one */
typedef __attribute__((ext_vector_type(4))) int vi4;
typedef __attribute__((ext_vector_type(16))) unsigned char vc16;

static vi4 make(int a) { vi4 v = {a, a + 1, a + 2, a + 3}; return v; }

int main()
{
    vi4 v = make(10);
    if (v.x != 10 || v.y != 11 || v.z != 12 || v.w != 13)
        return 1;
    if (v.r != 10 || v.g != 11 || v.b != 12 || v.a != 13)
        return 2;
    v.z = 40;
    v.w += 2;
    const int &copy = v.x;
    v.x = 5;
    if (v[0] != 5 || v[2] != 40 || v[3] != 15 || copy != 10)
        return 3;
    const int &reference_to_vec_element = vi4(7).y;
    if (make(1).w != 4 || reference_to_vec_element != 7)
        return 4;
    vc16 c = {0};
    c.sA = 9;
    c.sf = 3;
    c.S0 = 1;
    if (c[10] != 9 || c[15] != 3 || c[0] != 1 || c.s1 != 0)
        return 5;
    const vi4 k = make(2);
    if (k.s3 != 5)
        return 6;
    return 0;
}
