// What a closure captures of another one is found before what calls it.
struct S;

fn eat(_: S) {}

fn call<F: Fn() -> i32>(f: F) -> i32 {
    f()
}

fn call_unit<F: Fn()>(f: F) {
    f()
}

fn changes() {
    let mut n = 0;
    let mut f = || {
        n += 1;
        n
    };
    let g = || f();
    call(g);
}

fn consumes() {
    let s = S;
    let f = move || eat(s);
    call_unit(|| f());
}

fn main() {
    changes();
    consumes();
}
