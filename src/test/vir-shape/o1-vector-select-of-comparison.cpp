// A vector conditional whose condition is a comparison: its lanes are 0 or all ones already, and
// are not compared with zero again (sema2/lower/vectors.cpp, lanes_are_masks).  Arm64 has the four
// lanes one by one; the comparison was made eight times.
// ROW: none
// TARGETS: a64
// LEVEL: -O1
// STAGE: redundant-extensions
//
// change: one comparison a lane
// COUNT: _Z5equalDv4_iS_: icmp: 4
//
// keep, never: a condition of any value is compared with zero
// COUNT: _Z3anyDv4_iS_S_: icmp: 4
typedef int Vector __attribute__((vector_size(16)));
Vector equal(Vector x, Vector y)
{
    return x == y ? x + 1 : y;
}
Vector any(Vector m, Vector x, Vector y)
{
    return m ? x : y;
}
