/* rust-run-edition: 2021 */
// exit-order.rs in the 2021 edition, where a block's tail has not
struct D(i32);
impl Drop for D {
    fn drop(&mut self) {
        print!("-{} ", self.0);
    }
}
impl D {
    fn g(&self) -> i32 {
        self.0
    }
}
fn id(d: D, n: i32, _x: i32) -> i32 {
    d.0 + n
}
fn yes(d: D, n: i32, _x: i32) -> bool {
    d.0 + n > 0
}
fn tail() -> i32 {
    let _a = D(1);
    id(D(3), D(7).g(), return 1)
}
fn statement() -> i32 {
    let _a = D(1);
    id(D(3), D(7).g(), return 1);
}
fn letting() -> i32 {
    let _a = D(1);
    let _x = id(D(3), D(7).g(), return 1);
}
fn inner() -> i32 {
    let _a = D(1);
    1 + id(D(3), D(7).g(), return 1)
}
fn arm(n: i32) -> i32 {
    let _a = D(1);
    let r = match n {
        0 => id(D(3), D(7).g(), return 1),
        _ => 2,
    };
    r
}
fn cond() -> i32 {
    let _a = D(1);
    if yes(D(3), D(7).g(), return 1) { 2 } else { 3 }
}
fn whiles() -> i32 {
    let _a = D(1);
    while yes(D(3), D(7).g(), return 1) {}
    3
}
fn guard(n: i32) -> i32 {
    let _a = D(1);
    match n {
        0 if yes(D(3), D(7).g(), return 1) => 2,
        _ => 2,
    }
}
fn right(b: bool) -> i32 {
    let _a = D(1);
    let r = b && yes(D(3), D(7).g(), return 1);
    r as i32
}
fn right_or(b: bool) -> i32 {
    let _a = D(1);
    let r = !b || yes(D(3), D(7).g(), return 1);
    r as i32
}
fn left(b: bool) -> i32 {
    let _a = D(1);
    let r = yes(D(3), D(7).g(), return 1) && b;
    r as i32
}
fn left_or(b: bool) -> i32 {
    let _a = D(1);
    let r = yes(D(3), D(7).g(), return 1) || b;
    r as i32
}
fn chain(b: bool) -> i32 {
    let _a = D(1);
    let r = b && b && yes(D(3), D(7).g(), return 1) && b;
    r as i32
}
fn cond_right(b: bool) -> i32 {
    let _a = D(1);
    if b && yes(D(3), D(7).g(), return 1) {
        2
    } else {
        3
    }
}
fn cond_let(b: bool) -> i32 {
    let _a = D(1);
    if let 5 = id(D(3), D(7).g(), return 1) {
        2
    } else {
        b as i32
    }
}
fn head(n: i32) -> i32 {
    let _a = D(1);
    match id(D(3), D(7).g(), return 1) {
        0 => n,
        _ => 2,
    }
}
fn closure() -> i32 {
    let _a = D(1);
    let f = || -> i32 { id(D(3), D(7).g(), return 1) };
    f()
}
fn closure_bare() -> i32 {
    let _a = D(1);
    let f = |b: i32| id(D(3), D(7).g(), return b);
    f(4)
}
fn returned() -> i32 {
    let _a = D(1);
    return id(D(3), D(7).g(), return 1);
}
fn body_block() -> i32 {
    let _a = D(1);
    let x = { id(D(3), D(7).g(), return 1) };
    x
}
fn tail_unsafe() -> i32 {
    let _a = D(1);
    unsafe { id(D(3), D(7).g(), return 1) }
}
fn looped() -> i32 {
    let _a = D(1);
    loop {
        id(D(3), D(7).g(), break 2);
    }
}
fn tail_tuple() -> (D, i32, i32) {
    let _a = D(1);
    (D(3), D(7).g(), return (D(0), 1, 2))
}
fn tail_struct() -> i32 {
    struct S {
        a: D,
        b: i32,
        c: i32,
    }
    let _a = D(1);
    S {
        a: D(3),
        b: D(7).g(),
        c: return 1,
    }
    .b
}
fn tail_struct2() -> S2 {
    let _a = D(1);
    S2 {
        a: D(3),
        b: D(7).g(),
        c: return S2 {
            a: D(0),
            b: 0,
            c: 0,
        },
    }
}
struct S2 {
    a: D,
    b: i32,
    c: i32,
}
fn tail_array() -> [D; 3] {
    let _a = D(1);
    [D(3), D(D(7).g()), return [D(0), D(0), D(0)]]
}
impl D {
    fn m(self, n: i32, _x: i32) -> i32 {
        self.0 + n
    }
}
fn tail_method() -> i32 {
    let _a = D(1);
    D(3).m(D(7).g(), return 1)
}
fn tail_paren() -> i32 {
    let _a = D(1);
    (id(D(3), D(7).g(), return 1))
}
fn tail_try(o: Option<i32>) -> Option<i32> {
    let _a = D(1);
    Some(id(D(3), D(7).g(), o?))
}
fn tail_closure() -> i32 {
    let _a = D(1);
    (|d: D, n: i32, _x: i32| d.0 + n)(D(3), D(7).g(), return 1)
}
fn main() {
    tail();
    println!("tail");
    statement();
    println!("statement");
    letting();
    println!("let");
    inner();
    println!("inner");
    arm(0);
    println!("arm");
    cond();
    println!("cond");
    whiles();
    println!("while");
    guard(0);
    println!("guard");
    right(true);
    println!("right");
    right_or(true);
    println!("right_or");
    left(true);
    println!("left");
    left_or(true);
    println!("left_or");
    chain(true);
    println!("chain");
    cond_right(true);
    println!("cond_right");
    cond_let(true);
    println!("cond_let");
    head(0);
    println!("head");
    closure();
    println!("closure");
    closure_bare();
    println!("closure_bare");
    returned();
    println!("return");
    body_block();
    println!("block");
    tail_unsafe();
    println!("unsafe");
    looped();
    println!("loop");
    tail_tuple();
    println!("tuple");
    tail_struct();
    println!("struct field");
    println!("{}", tail_struct2().c);
    tail_array();
    println!("array");
    tail_method();
    println!("method");
    tail_paren();
    println!("paren");
    tail_try(None);
    println!("try");
    tail_closure();
    println!("callee closure");
}
