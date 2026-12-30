/* rust-run-needs: std */
/* rust-run-edition: 2021 */
/* rust-run-flags: --extern value=crates/loaded/value.rs --extern-edition value=2021 --extern word=crates/loaded/word.rs --extern-edition word=2021 --extern user=crates/loaded/user.rs --extern-edition user=2021 --extern-use user=word=word */
/* --extern only makes a crate known; what loads it is a name in the program or
   in a crate that is loaded.  `value` is not: its impl would leave open what
   an i32 is compared with. */
fn main() {
    let none: Vec<i32> = vec![];
    assert_eq!(none, vec![]);
    let doubled = [1, 2].iter().map(|n: &i32| n * 2).collect::<Vec<_>>();
    assert_eq!(doubled, vec![2, "4".parse().unwrap()]);
    println!("{} {}", user::is_word(7), user::is_word(8));
}
