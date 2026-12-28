/* What a coroutine that may move has lent of itself where it stops: a reference
   to it would lead to where it was.  One that is `static`, or async, stays. */
#![feature(coroutines, stmt_expr_attributes, gen_blocks, yield_expr)]
#![allow(unused_must_use)]

struct Unit;
impl Unit {
    fn see(&self, _: ()) {}
}

fn main() {
    let outside = 1;
    #[coroutine]
    || {
        let a = 3;
        let b = &a;
        yield;
        println!("{b}");
    };
    #[coroutine]
    || {
        let a = 3;
        println!("{}", &a);
        yield;
        /* not in it, and there for good */
        let (b, c) = (&outside, &5);
        yield;
        Unit.see(yield);
        println!("{b}{c}");
    };
    #[coroutine]
    move || {
        let b = &outside;
        yield;
        println!("{b}");
    };
    #[coroutine]
    static || {
        let a = 3;
        let b = &a;
        yield;
        println!("{b}");
    };
    gen {
        let a = 1;
        let b = &a;
        yield 2;
        yield *b;
    };
}
