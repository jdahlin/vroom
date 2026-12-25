/* rust-run-needs: core */
// closures called once that are temporaries, or parts of one
struct D(i32);
impl Drop for D {
    fn drop(&mut self) {
        println!("-{}", self.0);
    }
}
impl D {
    fn g(&self) -> i32 {
        self.0
    }
}
fn eat(d: D) {
    println!("eat {}", d.0);
}
fn mk(n: i32) -> impl FnOnce() -> i32 {
    let d = D(n);
    move || {
        let e = d;
        e.0
    }
}
fn add(a: String) -> impl FnOnce(String) -> String {
    move |b| a + &b
}
fn main() {
    let s = D(1);
    (move || eat(s))();
    println!("{}", mk(3)());
    println!("{}", add("x".to_string())("y".to_string()));
    println!("{}", ((mk(4), 1).0)());
    println!("{}", ((mk(5),).0)());
    let b: Box<dyn FnOnce() -> i32> = Box::new(mk(6));
    println!("{}", b());
    let t = (mk(7), D(8));
    println!("{}", (t.0)());
    println!("{}", t.1 .0);
    for i in 10..12 {
        (move || eat(D(i)))();
    }
    let quits = || -> Option<i32> {
        let d = D(20);
        (move |n: i32| d.0 + n)(None?);
        None
    };
    println!("{:?}", quits());
    println!("end");
}
