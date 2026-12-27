// An `if` without `else` is a `()`, and no trait's name is a type.
trait Named {
    fn name(&self) -> u8;
}

fn number(b: bool) -> u8 {
    if b {
        1
    }
}

fn takes(_: Named) {}

fn main() {
    let a: i32 = if true { 1 };
    let c = if a == 1 { 2 };
    if a == 2 {
        "text"
    }
    number(true);
}
