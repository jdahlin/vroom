/* rust-fail-flags: --edition=2021 */
// What is used without a value, or after it has moved, on some way through
// the body.
struct String;

impl String {
    fn new() -> String {
        String
    }
    fn clear(&mut self) {}
    fn len(&self) -> usize {
        0
    }
}

struct P {
    a: String,
    b: String,
}

fn eat<T>(_: T) {}

fn twice(x: String) {
    eat(x);
    eat(x);
}

fn whole_after_part(x: P) {
    eat(x.a);
    eat(x);
}

fn never_given(c: bool) {
    let x: i32;
    if c {
        x = 1;
    }
    println!("{}", x);
}

fn in_a_loop(x: String) {
    loop {
        eat(x);
    }
}

fn after_a_match(x: Option<String>) {
    match x {
        Some(s) => eat(s),
        None => {}
    }
    eat(x);
}

fn into_a_closure(x: String) {
    let c = move || x.len();
    println!("{}", x.len());
    c();
}

fn part_borrowed(x: (String, String)) {
    eat(x.0);
    let (ref a, _) = x;
    eat(a);
}

fn any<T>(x: T) {
    eat(x);
    eat(x);
}

fn part_of_moved(mut x: P) {
    eat(x);
    x.a = String::new();
}

fn part_of_nothing() {
    let x: P;
    x.a = String::new();
}

fn list(v: [String; 2]) {
    for s in v {}
    for s in v {}
}

fn in_a_closure() {
    let c = || {
        let s = String::new();
        eat(s);
        eat(s);
    };
    c();
}

fn in_a_guard(x: Option<String>) {
    match x {
        Some(_) if {
            eat(x);
            false
        } => {}
        y => eat(y),
    }
}

fn from_an_array(v: [String; 3]) {
    let [a, _, _] = v;
    eat(a);
    let [b, c, _] = v;
}

fn or(x: Result<String, String>) {
    let (Ok(s) | Err(s)) = x;
    eat(s);
    eat(x);
}

fn main() {}
