/* rust-run-flags: --edition=2015 --extern symbols=crates/symbols.rs --extern-edition symbols=2015 */
/* Another crate's functions that only their symbols lead to */
extern crate symbols;

extern "Rust" {
    fn own_two() -> u8;
    fn own_three() -> u8;
}

fn main() {
    println!("{} {}", unsafe { own_two() }, unsafe { own_three() });
}
