// The fields that a pattern names twice, leaves out or makes up.
struct S(u8, u8, u8);
struct P {
    a: u8,
    b: u8,
    c: u8,
}

fn main() {
    let S { 0: _a, 0: _b, .. } = S(1, 2, 3);
    let P { a: _c, a: _d, .. } = P { a: 1, b: 2, c: 3 };
    let S { 0: _e } = S(1, 2, 3);
    let P { a: _f, b: _g } = P { a: 1, b: 2, c: 3 };
    let P { d: _h } = P { a: 1, b: 2, c: 3 };
    let P { a: _i, b: _j, e: _k } = P { a: 1, b: 2, c: 3 };
    let _l = S { 00: 1 };
}
