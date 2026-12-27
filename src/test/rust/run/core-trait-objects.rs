/* rust-run-needs: core */
/* what is asked of a value behind a `dyn`, and core's own objects */
use std::mem::{align_of_val, size_of_val};
trait Shape {
    fn sides(&self) -> u32;
}
impl Shape for [u16; 3] {
    fn sides(&self) -> u32 {
        self.len() as u32
    }
}
impl Shape for () {
    fn sides(&self) -> u32 {
        0
    }
}
fn sum(numbers: &mut dyn Iterator<Item = u32>) -> u32 {
    numbers.take(3).map(|x| x * 2).sum()
}
fn longest<'a>(by: &dyn Fn(&str) -> usize, texts: &[&'a str]) -> &'a str {
    texts.iter().copied().max_by_key(|t| by(t)).unwrap()
}
fn main() {
    let shapes: [&dyn Shape; 2] = [&[1u16, 2, 3], &()];
    for s in shapes.iter() {
        println!("{} {} {}", s.sides(), size_of_val(*s), align_of_val(*s));
    }
    let widest = shapes.iter().max_by_key(|s| s.sides());
    println!("{}", widest.map_or(9, |s| s.sides()));
    let mut numbers = 1..10;
    println!("{} {}", sum(&mut numbers), sum(&mut numbers));
    println!("{}", longest(&|t| t.len(), &["one", "three", "four"]));
    println!("{}", longest(&str::len, &["a", "bc"]));
}
