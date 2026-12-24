// the Fn traits as bounds, for functions and pointers to them

fn twice<F: Fn(i32) -> i32>(f: F, x: i32) -> i32 {
    f(f(x))
}
fn map<T: Copy, R: Copy + Default, F>(xs: [T; 3], mut f: F) -> [R; 3]
where
    F: FnMut(T) -> R,
{
    let mut out = [R::default(); 3];
    for i in 0..3 {
        out[i] = f(xs[i]);
    }
    out
}
fn once<F: FnOnce(i32, u8) -> R, R>(f: F) -> R {
    f(1, 2)
}
fn inc(x: i32) -> i32 {
    x + 1
}
fn half(x: i32) -> f64 {
    x as f64 / 2.0
}
fn pair(a: i32, b: u8) -> (i32, u8) {
    (a, b)
}
fn show<F: Fn()>(f: &F) {
    f();
    (*f)();
}
fn hello() {
    println!("hello");
}
fn main() {
    println!(
        "{} {:?} {:?}",
        twice(inc, 5),
        map([1, 2, 3], half),
        once(pair)
    );
    println!("{}", twice(i32::abs as fn(i32) -> i32, -5));
    show(&hello);
}
