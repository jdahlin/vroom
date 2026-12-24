// a method of two traits in scope
use std::fmt;
use std::fmt::Display;
trait One {
    fn name(&self) -> i32;
}
trait Two {
    fn name(&self) -> i32;
}
impl One for i32 {
    fn name(&self) -> i32 {
        1
    }
}
impl Two for i32 {
    fn name(&self) -> i32 {
        2
    }
}
struct Letter(char);
impl fmt::Debug for Letter {
    fn fmt(&self, f: &mut fmt::Formatter) -> fmt::Result {
        self.0.fmt(f)
    }
}
fn main() {
    println!("{}", 5i32.name());
}
