// &e of a value made from a constant with a destructor is a temporary: the
// constant's copy is dropped; that of a value without one lives on
struct D(u32);
impl Drop for D {
    fn drop(&mut self) {
        println!("-{}", self.0);
    }
}
struct W {
    d: D,
    n: u32,
}
const A: W = W { d: D(1), n: 2 };
const N: Option<D> = None;
const T: (D, [u32; 2]) = (D(3), [4, 5]);
const P: (Option<D>, u32) = (None, 6);
fn none() -> &'static Option<D> {
    &None
}
fn named() -> &'static Option<D> {
    &N
}
fn pair() -> &'static (Option<D>, u32) {
    &(None, 7)
}
fn list() -> &'static [D] {
    &[]
}
fn part() -> &'static u32 {
    &(P.1 + 1)
}
fn stomp() -> u32 {
    let a = [9u32; 64];
    let mut s = 0;
    for x in &a {
        s += *x;
    }
    s
}
fn main() {
    println!("{}", A.n + 1);
    println!("a");
    let r = &(A.n + A.d.0);
    println!("{r}");
    let r = &(A.n == 2);
    println!("{r}");
    let r = &-(A.n as i32);
    println!("{r}");
    let r = &(1, A.n);
    println!("{}", r.1);
    let r = &[A.n, 3];
    println!("{}", r[0]);
    let r = &Some(A.n);
    println!("{}", r.is_some());
    let r = &A.n;
    println!("{r}");
    let r = &(T.1[1] + 1);
    println!("{r}");
    let r = &(&A, 1);
    println!("{}", r.1);
    let r = &(&A as *const W as usize != 0);
    println!("{r}");
    let r = &(D(8), 9).1;
    println!("{r}");
    let r = &(const { W { d: D(10), n: 2 } }.n + 1);
    println!("{r}");
    let r = &!(A.n > 1 && true);
    println!("{r}");
    let (a, b, c, d) = (none(), named(), pair(), part());
    let s = stomp();
    println!(
        "{} {} {} {} {} {s}",
        a.is_none(),
        b.is_none(),
        c.1,
        d,
        list().len()
    );
    println!("end");
}
