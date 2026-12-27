// type errors, each at the expression that has it
struct Point {
    x: i32,
}
fn is_even(x: i32) -> bool {
    x % 2
}
fn main() {
    let small: u8 = 300;
    let p = Point { x: 1, y: 2 };
    let q = Point { x: "one" };
    let n: i32 = 1.5;
    if n {
        println!("{}", p);
    }
    undefined(q);
    is_even(1, 2);
    let mixed = 1u8 + 1u16;
    let c = 65u32 as char;
}
