// what a number is not, before its type is decided

struct S(u8);

fn main() {
    let a: S = 9.();
    let b: S = 1(2);
    let c: S = 1[0];
    let d: S = *1;
    let e: S = 1.x;
    for i in 1 {}
    let (f, g) = 1;
    let h = 1?;
}
