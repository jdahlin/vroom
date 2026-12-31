/* The impls that a crate does not load are not known in it: joining's
   `String + &String` has one impl to choose from, whatever adding has. */
/* rust-run-needs: newer std */
/* rust-run-edition: 2021 */
/* rust-run-flags: --extern adding=crates/adding.rs --extern joining=crates/joining.rs */
fn main() {
    println!("{}", joining::join(&"x".to_string()));
    println!("{}", "a".to_string() + adding::Smart("b".to_string()));
}
