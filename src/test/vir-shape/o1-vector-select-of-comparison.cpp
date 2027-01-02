// A vector conditional whose condition is a comparison: its lanes are 0 or all ones already, and
// are not compared with zero again (sema/lower/vectors.cpp, lanes_are_masks).  Arm64 compares
// all four at once; the comparison was made twice, lane by lane.
// ROW: none
// TARGETS: a64
// LEVEL: -O1
// STAGE: redundant-extensions
//
// change: one comparison of the lanes
// COUNT: _Z5equalDv4_iS_: icmp: 1
//
// keep, never: a condition of any value is compared with zero
// COUNT: _Z3anyDv4_iS_S_: icmp: 1
typedef int Vector __attribute__((vector_size(16)));
Vector equal(Vector x, Vector y)
{
    return x == y ? x + 1 : y;
}
Vector any(Vector m, Vector x, Vector y)
{
    return m ? x : y;
}
