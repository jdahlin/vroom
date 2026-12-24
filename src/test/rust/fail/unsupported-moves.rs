// Values with a destructor that move.
struct D(u8);

impl Drop for D {
    fn drop(&mut self) {}
}

fn takes(_: D) {}

fn main() {
    let a = D(1);
    takes(a);
    let b = (D(1), 2);
    let c = D(1);
    let f = move || c.0;
    f();
    let d = D(1).0;
    let mut e = D(1);
    e = D(2);
}
