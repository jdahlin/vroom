/* rust-run-needs: core */
// core's own fmt: exponents, padding, and the types that only it can write
use std::cell::Cell;
use std::fmt::{self, Write};
struct Upper<'a, 'b>(&'a mut fmt::Formatter<'b>);
impl<'a, 'b> fmt::Write for Upper<'a, 'b> {
    fn write_str(&mut self, s: &str) -> fmt::Result {
        for c in s.chars() { self.0.write_char(c.to_ascii_uppercase())?; }
        Ok(())
    }
}
struct Loud(f64);
impl fmt::Display for Loud {
    fn fmt(&self, f: &mut fmt::Formatter<'_>) -> fmt::Result { write!(Upper(f), "x{:e}y{:?}", self.0, Some("z")) }
}
struct List(&'static [(u8, char)]);
impl fmt::Debug for List {
    fn fmt(&self, f: &mut fmt::Formatter<'_>) -> fmt::Result {
        if f.alternate() { f.debug_map().entries(self.0.iter().map(|p| (p.0, p.1))).finish() }
        else { f.debug_set().entries(self.0.iter()).finish() }
    }
}
const C: Cell<i32> = Cell::new(5);
fn main() {
    println!("{:e} {:E} {:e} {:.2e} {:e} {:e}", 1234.5, 0.00012, 1500, 123456.0, 0.0, 7u8);
    println!("{:10.3e}| {:<+12e}| {:012e}| {:e}", 1234.5, 2.0, -3.25, u64::MAX);
    println!("{} {:>12}|", Loud(1500.0), format_args!("{:>3}", 2));
    println!("{:?} {:#?}", List(&[(1, 'a'), (2, 'b')]), List(&[(1, 'a')]));
    println!("{:?} {:?} {:?} {:?}", ..=3, 2.., .., 1..=2);
    println!("{:?} {:?} {:?}", "a b".split(' '), "a".parse::<i32>(), "x".parse::<f64>());
    println!("{:?} {:?}", std::cmp::Reverse(1), std::num::NonZeroU8::new(3));
    println!("{:?} {:#?}", (1, [Some(2.5), None]), (1, [Some("t")]));
    println!("{:?} {}", std::str::from_utf8(&[65, 255]), std::str::from_utf8(&[65, 255]).unwrap_err());
    // (a constant with a Cell is a new value where it is named)
    C.set(9);
    let c = &C;
    c.set(1);
    println!("{} {} {:?}", c.get(), C.get(), C);
}
