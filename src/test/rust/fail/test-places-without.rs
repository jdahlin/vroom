/* the same without --test */
#[test]
struct S;
impl S {
    #[test]
    fn method() {}
}
#[test]
fn good() -> Missing {}
fn main() {}
