// what is read behind a syntax error: all that is outside the block or the list it is in
struct Fields {
    a: u8 b: u8,
}

enum Choice {
    One
    Two,
}

fn lists(a: u8 b: u8) -> u8 {
    a
}

fn block() {
    let a = 1 2;
    let not_read: Missing = 3;
}

fn arms(a: u8) -> u8 {
    match a {
        0 => 1,
        1 2 => 3,
        _ => missing(),
    }
}

fn new_line() {
    let a = 1
    let b: u8 = "";
}

const UNTYPED = 1;

extern "C" {
    fn with_self(&mut self) {}
}

fn method(&self) {}

struct Of;
impl Of {
    reuse <Of>::*;
}

fn main() {
    let a: u8 = "read";
}
