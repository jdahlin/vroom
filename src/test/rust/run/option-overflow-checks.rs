/* -Coverflow-checks asks for the checks that a level leaves out. */
/* rust-run-needs: core */
/* rust-run-flags: -Coverflow-checks=on -Cdebug-assertions=on */
fn main() {
    println!("{} {}", cfg!(debug_assertions), i32::MAX.wrapping_add(1));
    let most = std::hint::black_box(255u8);
    println!("{}", most + 1);
}
