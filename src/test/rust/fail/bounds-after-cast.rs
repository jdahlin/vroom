// no type with more than one bound without parentheses after `as`
trait A {}
fn main() {
    let a = 1u8;
    let _ = a as u8 + 1;
    let _: fn() -> A + Send;
}
