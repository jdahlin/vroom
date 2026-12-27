/* rust-run-edition: 2018 */
/* Until 2021 a closure has all of each variable that it names, behind those
   that it uses: also one whose value nothing looks at, and all of one that a
   pattern or a struct's base takes parts of. */
struct Loud(u32);
impl Drop for Loud {
    fn drop(&mut self) {
        println!("dropped {}", self.0);
    }
}
struct Pair {
    a: Loud,
    b: Loud,
}
fn make() -> (Loud, Loud, Loud) {
    (Loud(0), Loud(1), Loud(2))
}

fn main() {
    let (a, b, c) = make();
    let f = move || {
        let _ = a;
        drop(b);
        let _x = &c;
    };
    println!("not called");
    drop(f);
    let (a, b, c) = make();
    let f = || {
        let g = move || {
            let _ = c;
            match a {
                _ => { let _x = &b; }
            };
        };
        g()
    };
    f();
    let pair = (Loud(3), Loud(4));
    let f = move || {
        let _ = pair.1;
    };
    drop(f);
    println!("parts");
    let pair = Pair { a: Loud(5), b: Loud(6) };
    let f = move || {
        let Pair { a, .. } = pair;
        drop(a);
        println!("in the closure");
    };
    f();
    let pair = Pair { a: Loud(7), b: Loud(8) };
    let f = move || {
        let other = Pair { a: Loud(9), ..pair };
        drop(other);
        println!("in the closure");
    };
    f();
    println!("end");
}
