#![deny(nonstandard_style)]
#![allow(dead_code, unused)]

struct lower;
struct Two_Words;
struct X86_64;
#[repr(C)]
struct as_in_c {
    Field: u8,
}
enum Kind {
    first,
    Second,
}
trait named {
    type item;
    const limit: u8;
    fn Call(Argument: u8);
}
impl named for X86_64 {
    type item = u8;
    const limit: u8 = 1;
    fn Call(_: u8) {}
}
fn Shout<'Life, t, const n: usize>(_: &'Life t) {}
static counter: u8 = 0;
const Mixed: u8 = 1;
mod Inner {}
#[unsafe(no_mangle)]
extern "C" fn CalledByC() {}

fn main() {
    let Local = 1;
    let as_in_c { Field } = as_in_c { Field: 1 };
    match 1u8 {
        Mixed => {}
        Other => {}
    }
}
