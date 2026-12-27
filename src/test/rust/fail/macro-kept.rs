/* rust-fail-flags: --extern kept=../run/crates/kept.rs --extern-edition kept=2021 */
/* a macro that its crate keeps, called by its path; `pub use inner::*` there
   does not give it away */
fn main() {
    println!("{}", kept::kept!());
}
