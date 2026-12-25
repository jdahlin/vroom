/* #[macro_use(a)]: only those */
/* rust-run-edition: 2018 */
/* rust-run-flags: --extern named=crates/named.rs --extern-edition named=2015 --extern macros=crates/macros.rs */
#[macro_use]
extern crate named;
#[macro_use(second)]
extern crate macros;

fn main() {
    println!("{} {}", first!(), second!());
}
