// an assignment to a pattern that is none, or whose parts are no places
#[derive(Clone, Copy)]
struct S {
    a: i32,
    b: i32,
}
struct T(i32, i32);
const Z: S = S { a: 0, b: 0 };

fn f(x: i32) -> i32 {
    x
}

fn main() {
    let (mut a, mut b) = (1, 2);
    f(a) = 3;
    (a, 5) = (1, 2);
    (a, b + 1) = (1, 2);
    Some(a) = Some(2);
    [a, b] = [1, 2, 3];
    (a, b) = (1, 2, 3);
    (a, .., b, ..) = (1, 2, 3);
    S { a, ..Z } = Z;
    S { a } = Z;
    T(a) = T(1, 2);
    let pair = (1, 2);
    let (mut p, mut q) = (&0, &0);
    (p, q) = &pair;
    let c = 1;
    (c, b) = (1, 2);
    (a, b) = ("x", 1);
    let s = S { a, .. };
    let u = _;
    let v = (_, 1);
}
