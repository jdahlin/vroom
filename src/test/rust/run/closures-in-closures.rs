struct Text { n: i32 }
fn consume(s: Text) -> i32 { s.n }
fn mk() -> impl FnOnce() -> i32 {
    let s = Text { n: 12 };
    let f = move || consume(s);
    || f()
}
fn mk_nested(n: i32) -> impl Fn(i32) -> i32 {
    let add = move |x| x + n;
    let twice = move |x| add(add(x));
    move |x| twice(x) * 2
}
fn mk_pair(n: i32) -> impl FnOnce() -> i32 {
    let s = Text { n };
    let pair = (move || consume(s), 3);
    move || { let (f, k) = pair; f() + k }
}
fn twice<F: FnOnce() -> i32 + Copy>(f: F) -> i32 { f() * 10 + f() }
fn both<F: FnMut() -> i32 + Copy>(mut f: F) -> i32 { let mut g = f; f() * 100 + f() * 10 + g() }
fn clobber(n: i32) -> i32 { let a = [n; 64]; let mut t = 0; for x in a { t += x; } t }
fn main() {
    let f = mk();
    let g = mk_nested(3);
    clobber(9);
    println!("{} {} {}", f(), g(1), mk_pair(4)());
    let mut n = 0;
    println!("{}", twice(move || { n += 1; n }));
    println!("{}", both(move || { n += 1; n }));
    println!("{}", n);
    n += 1;
    println!("{}", n);
}
