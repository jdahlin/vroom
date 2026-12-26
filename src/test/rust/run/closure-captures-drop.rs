/* What a closure that is called once captured is dropped as the fields of a
   value are, the first first, behind its own variables; also if it panics. */
/* rust-run-needs: newer std */
struct Said(&'static str);
impl Drop for Said {
    fn drop(&mut self) {
        println!("drop {}", self.0);
    }
}

fn made() -> (Said, Said, Said) {
    (Said("a"), Said("b"), Said("c"))
}

fn main() {
    let (a, b, c) = made();
    let f = move || {
        let _own = Said("own");
        drop(b);
        let _ = (&a, &c);
    };
    f();
    println!("not called");
    let (a, b, c) = made();
    let f = move || {
        let _ = (&a, &b);
        drop(c);
    };
    drop(f);
    println!("panics");
    let (a, b, c) = made();
    let result = std::panic::catch_unwind(move || {
        let _ = (&a, &c);
        drop(b);
        panic!("here");
    });
    println!("{}", result.is_err());
}
