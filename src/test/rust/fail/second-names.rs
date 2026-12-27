// The second of two things with one name is where the error is, by what the two are.
mod a {
    pub fn f() {}
    pub mod inner {}
}
mod b {
    pub fn f() {}
}
use a::f;
use b::f;

use a::inner;
mod inner {}

fn one() {}
struct One;
fn one() {}

fn main() {}
