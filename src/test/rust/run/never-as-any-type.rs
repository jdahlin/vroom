/* rust-run-needs: std */
/* what never gives a value is of whatever type is asked for later */
struct Holder {
    f: fn(&Box<dyn Fn()>),
}

fn stop() -> bool {
    std::env::args().count() == 99
}

fn main() {
    if stop() {
        let x = todo!();
        let holder = Holder { f: |_| {} };
        (holder.f)(&x);
    }
    if stop() {
        let x = loop {};
        let _: &u8 = &x;
    }
    if stop() {
        let x = (loop {},);
        let _: ((),) = x;
    }
    if stop() {
        let x = [loop {}];
        let _: [u8; 1] = x;
    }
    let mut u = ((), 3);
    if stop() {
        u = (loop {}, 4);
    }
    println!("{:?}", u);
}
