/* rust-run-needs: newer std */
/* rust-run-edition: 2024 */
// move(value) in a closure is found where the closure is made (move_expr)
#![feature(move_expr, gen_blocks, closure_lifetime_binder, ergonomic_clones, try_blocks)]
#![allow(incomplete_features)]
use std::iter::FusedIterator;
use std::rc::Rc;

fn counted() -> impl FusedIterator<Item = u8> {
    gen { yield 42 }
}

fn main() {
    let shared = Rc::new(String::from("hello"));
    let outer = || {
        let inner = || move(shared.clone());
        println!("{}", Rc::strong_count(&shared));
        let mine = inner();
        println!("{mine} {}", Rc::strong_count(&shared));
    };
    outer();
    println!("{}", Rc::strong_count(&shared));
    let list = vec![1, 2, 3];
    let shows = || println!("{:?}", &move(list));
    shows();
    let number = 22;
    let adds = || move(number) + number;
    println!("{} {}", adds(), adds());
    let nested = || || (move(move(shared.clone()))).len();
    println!("{} {}", nested()(), Rc::strong_count(&shared));
    let _ = for<'a> async |x: &'a u8| -> u8 { *x };
    let _ = async use { shared.len() };
    println!("{:?}", counted().collect::<Vec<_>>());
    let of_try: Result<i32, i32> = try {
        let Some(x) = None else { Err(1)? };
        x
    };
    println!("{of_try:?}");
}
