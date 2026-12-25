// a fn pointer says how it is called, and whether that is safe
unsafe fn raw(x: i32) -> i32 { x }
extern "C" fn foreign(x: i32) -> i32 { x }
fn main() {
    let f: unsafe fn(i32) -> i32 = raw;
    f(1);
    let g: fn(i32) -> i32 = raw;
    let h: fn(i32) -> i32 = foreign;
    let k: extern "C" fn(i32) -> i32 = foreign;
    println!("{} {} {}", g(1), h(1), k(1));
}
