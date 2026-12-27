/* Fields are placed so that the padding is least, a variant that no value can
   be made of takes no room, and a packed type keeps its fields together. */
/* rust-run-needs: core */
use std::mem::{align_of, align_of_val, size_of, size_of_val};

#[allow(dead_code)]
struct Mixed {
    a: u8,
    b: u32,
    c: u8,
    d: u64,
    e: u16,
}

#[repr(C)]
struct Declared {
    a: u8,
    b: u32,
    c: u8,
}

#[allow(dead_code)]
enum Choice {
    First(u8, u32, u8),
    Second(u16, u8),
    Third,
}

enum Nothing {}

#[repr(C, packed(2))]
struct Packed<T: ?Sized>(u8, std::mem::ManuallyDrop<T>);

struct Tail<T: ?Sized> {
    a: u8,
    b: u32,
    tail: T,
}

fn unwrap(r: Result<u64, Nothing>) -> u64 {
    match r {
        Ok(v) => v,
        Err(never) => match never {},
    }
}

fn main() {
    println!("{} {}", size_of::<Mixed>(), align_of::<Mixed>());
    println!("{}", size_of::<Declared>());
    println!("{}", size_of::<(u8, u32, u8)>());
    println!("{}", size_of::<Choice>());
    println!("{}", size_of::<Result<u64, Nothing>>());
    println!("{}", size_of::<Option<Nothing>>());
    println!("{}", unwrap(Ok(7)));
    let ok: Result<u64, Nothing> = Ok(9);
    println!("{}", ok.is_ok());

    let m = Mixed { a: 1, b: 2, c: 3, d: 4, e: 5 };
    println!("{} {} {} {} {}", m.a, m.b, m.c, m.d, m.e);
    let d = Declared { a: 1, b: 2, c: 3 };
    println!("{} {} {}", d.a, d.b, d.c);
    match Choice::First(1, 2, 3) {
        Choice::First(a, b, c) => println!("{a} {b} {c}"),
        Choice::Second(a, b) => println!("{a} {b}"),
        Choice::Third => println!("third"),
    }

    let sized = Packed(1, std::mem::ManuallyDrop::new(2u64));
    let object: &Packed<dyn Send> = &sized;
    println!("{} {}", size_of_val(object), align_of_val(object));
    let tail: &Tail<[u8]> = &Tail { a: 1, b: 2, tail: [3, 4, 5] };
    println!("{} {} {:?}", tail.a, tail.b, &tail.tail);
}
