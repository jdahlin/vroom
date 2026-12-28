/* Constants that are equal are one: a program may see it by their addresses. */

type Big = [u64; 8];

struct Pair {
    a: isize,
    b: &'static Big,
}

const BIG: &Big = &[13, 14, 10, 13, 11, 14, 14, 15];
const PAIR: &Pair = &Pair { a: 15, b: BIG };

fn same<T: ?Sized>(a: *const T, b: *const T) -> bool {
    a == b
}

fn main() {
    assert!(same(BIG, PAIR.b) && PAIR.a == 15);
    assert!(same(&0u8, &0u8));
    assert!(!same(&0u8, &1u8));
    let [text, other, more] = [&"text", &"text", &"next"];
    assert!(same(text, other) && !same(text, more));
}
