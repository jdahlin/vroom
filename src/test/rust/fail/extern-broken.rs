/* an error in another crate is one of this compile */
/* rust-fail-flags: --extern broken=crates/broken.rs */
fn main() {
    println!("{}", broken::number());
}
