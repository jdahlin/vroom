/* constants whose evaluation fails, or that call what cannot be run */
fn plain() -> usize {
    3
}
const fn checked(n: u32) -> u32 {
    if n > 3 {
        panic!("too large");
    }
    n
}
const fn sum(n: u8) -> u8 {
    n + 200
}
const fn item(i: usize) -> usize {
    let a = [1, 2, 3];
    a[i]
}
const fn quotient(a: i32, b: i32) -> i32 {
    a / b
}
const fn endless() -> usize {
    let mut i = 0;
    while i < 1 {
        i += 0;
    }
    i
}
const PANICS: u32 = checked(5);
const GOOD: u32 = checked(3);
const OVERFLOWS: u8 = sum(100);
const DIVIDES: (i32, i32) = (1, quotient(1, 0));
const OUTSIDE: usize = item(7);
const LONG: usize = endless();
const LOOPS: usize = again();
const fn again() -> usize {
    LOOPS + 1
}
fn main() {}
