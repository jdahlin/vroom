// A static may have another's address, or its own, but not read what is not
// written yet.
struct F {
    r: &'static F,
    n: i32,
}

static FINE: F = F { r: &OTHER, n: 1 };
static OTHER: F = F { r: &FINE, n: 2 };
static ITSELF: u32 = ITSELF;
static A: F = F { r: &B, n: B.n };
static B: F = F { r: &A, n: A.n };

fn main() {}
