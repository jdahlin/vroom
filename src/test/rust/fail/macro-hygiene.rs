// what a macro writes and what it is given do not name each other's
// variables and labels; an error in a macro says which call led to it
macro_rules! reads { () => { outside + 1 }; }
macro_rules! declares { ($e:expr) => {{ let inside = 1; $e }}; }
macro_rules! jumps { () => { break 'out }; }
macro_rules! takes_self { () => { self.0 }; }
macro_rules! adds { ($e:expr) => { $e + true }; }
macro_rules! nested { ($e:expr) => { adds!($e) }; }
struct S(i32);
impl S { fn get(&self) -> i32 { takes_self!() } }
fn main() {
    let outside = 1;
    reads!();
    declares!(inside);
    'out: loop { jumps!() }
    nested!(1);
    S(1).get();
}
