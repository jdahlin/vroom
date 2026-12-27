/* rust-run-needs: std */
/* rust-run-edition: 2021 */
// Programs that are right although a variable moves, or has no value yet, on
// some of the ways through them: nothing here may be refused.
struct P {
    a: String,
    b: String,
}

union U {
    a: u32,
    b: f32,
}

fn eat<T>(_: T) {}

fn late(c: bool) -> i32 {
    let x;
    if c {
        x = 1;
    } else {
        x = 2;
    }
    x
}

fn late_in_a_loop() -> i32 {
    let x;
    loop {
        x = 3;
        break;
    }
    x
}

fn never() -> i32 {
    let x: i32;
    let y: i32 = loop {
        x = 4;
        break x;
    };
    y + x
}

fn moved_then_left(x: String, n: i32) -> usize {
    let mut i = 0;
    while i < 3 {
        if i == n {
            eat(x);
            return 1;
        }
        i += 1;
    }
    x.len()
}

fn given_again(mut x: String) -> String {
    for i in 0..3 {
        eat(x);
        x = i.to_string();
    }
    x
}

fn parts(mut p: P) -> P {
    eat(p.a);
    let P { ref b, .. } = p;
    p.a = b.clone();
    p
}

fn boxed(p: Box<P>) -> String {
    let a = p.a;
    let b = p.b;
    a + &b
}

fn nothing_of_it(x: String) -> String {
    let _ = x;
    match x {
        _ => {}
    }
    x
}

fn guards(x: Option<String>) -> String {
    match x {
        Some(s) if s.is_empty() => s,
        Some(s) => s + "!",
        None => String::new(),
    }
}

fn reborrowed(v: &mut Vec<i32>) {
    fn push(v: &mut Vec<i32>) {
        v.push(1);
    }
    push(v);
    push(v);
    let p = v as *mut Vec<i32>;
    unsafe { (*p).push(2) };
    v.push(3);
}

fn captured() -> usize {
    let s = String::from("abc");
    let t = String::from("de");
    let c = || s.len();
    let n = c() + s.len();
    let d = move || t;
    n + d().len()
}

fn result(x: Result<String, String>) -> Result<usize, String> {
    let s = x?;
    let n = s.len();
    drop(s);
    Ok(n)
}

fn base(p: P) -> (P, String) {
    let q = P { a: String::from("q"), ..p };
    (q, p.a)
}

fn no_value(u: &mut U) -> f32 {
    let v: U;
    v = U { a: 0 };
    u.a = unsafe { v.a };
    unsafe { u.b }
}

fn main() {
    println!("{} {} {} {}", late(true), late(false), late_in_a_loop(), never());
    println!("{}", moved_then_left(String::from("four"), 7));
    println!("{}", given_again(String::new()));
    let p = parts(P { a: String::from("a"), b: String::from("b") });
    println!("{} {}", p.a, p.b);
    println!("{}", boxed(Box::new(p)));
    println!("{}", nothing_of_it(String::from("kept")));
    println!("{}", guards(Some(String::from("hello"))));
    let mut v = Vec::new();
    reborrowed(&mut v);
    println!("{:?}", v);
    println!("{}", captured());
    println!("{:?} {:?}", result(Ok(String::from("xy"))), result(Err(String::from("no"))));
    let (q, a) = base(P { a: String::from("1"), b: String::from("2") });
    println!("{} {} {}", q.a, q.b, a);
    println!("{}", no_value(&mut U { b: 1.5 }));
}
