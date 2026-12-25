/* a range with no beginning, and one that leaves its end out, as patterns;
   `..` before a comma or the end is what is not looked at */
const MOST: i32 = 7;
fn of(x: i32) -> u8 { match x { ..0 => 1, 0..MOST => 2, MOST.. => 3 } }
fn low(x: u8) -> bool { matches!(x, ..10 | 200..) }
fn in_slice(x: &[u8]) -> u8 { match x { [..5, ..] => 1, [.., ..5] => 2, [] => 3, _ => 4 } }
fn main() {
    println!("{} {} {} {}", of(-1), of(0), of(6), of(7));
    println!("{} {} {}", low(9), low(10), low(255));
    println!("{} {} {} {}", in_slice(&[4, 9]), in_slice(&[9, 4]), in_slice(&[]), in_slice(&[9]));
}
