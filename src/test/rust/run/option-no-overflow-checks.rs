/* -Coverflow-checks=off leaves the checks out at every level. */
/* rust-run-needs: core */
/* rust-run-flags: -Coverflow-checks=off -Cdebug-assertions=no */
fn main() {
    let most = std::hint::black_box(255u8);
    println!("{} {}", most + 1, cfg!(debug_assertions));
}
