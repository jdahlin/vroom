/* What is reached, though a part of it alone looks as if it were not */
#![deny(unreachable_patterns, unreachable_code)]
fn parts(v: &[u8]) -> u32 {
    match (v,) {
        ([] | [0 | 1..=255] | [_, ..],) => v.len() as u32,
    }
}
fn cast(early: bool) -> u32 {
    if early {
        _ = (return 7) as u32;
    }
    3
}
trait Kept<'t> {
    fn all<'a, 'b, P: Clone>(&self, x: &'a u32, y: &'b u32, p: P) -> u32;
}
struct Own<Y>(Y);
/* (an impl may ask for less, by other names) */
impl<'t, Y> Kept<'t> for Own<Y> {
    fn all<'c, 'd, Q>(&self, x: &'c u32, y: &'d u32, _p: Q) -> u32 {
        x + y
    }
}
fn main() {
    println!("{} {} {}", parts(&[]), parts(&[4]), parts(&[1, 2]));
    println!("{} {}", cast(true), cast(false));
    println!("{}", Own(1).all(&1, &2, 'a'));
}
