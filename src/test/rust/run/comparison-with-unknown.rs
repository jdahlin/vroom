/* `a == b` where only what comes later says what b is, and a's type can be
   compared with more than one. */
/* rust-run-edition: 2021 */
/* rust-run-needs: newer std */
#[derive(PartialEq, Debug)]
struct Id(String);
impl<T: ?Sized + AsRef<str>> PartialEq<T> for Id {
    fn eq(&self, other: &T) -> bool {
        self.0 == other.as_ref()
    }
}
const A: &str = "a";
fn main() {
    let id = Id("a".to_string());
    let name = &id;
    let mut seen = Vec::new();
    for _ in 0..2 {
        if seen.iter().any(|i| name == i) {
            println!("again");
        } else {
            seen.push(A);
        }
    }
    println!("{:?}", seen);
}
