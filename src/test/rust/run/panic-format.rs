// println! of a value whose fmt returns Err
struct Fails;
impl std::fmt::Display for Fails {
    fn fmt(&self, _f: &mut std::fmt::Formatter) -> std::fmt::Result {
        Err(std::fmt::Error)
    }
}
fn main() {
    println!("before");
    println!("{}", Fails);
    println!("after");
}
