/* An enum as a number, in a constant and where the program runs: of one
   variant, whose value takes no memory, and with numbers that are said by
   other variants of the same enum. */
/* rust-run-needs: std */
#[derive(Clone, Copy)]
enum One {
    Only = 7,
}
#[derive(Clone, Copy)]
#[repr(u8)]
enum Chain {
    A = 3,
    B = Chain::A as u8 * 2,
    C,
    D = Chain::C as u8 + Chain::B as u8,
}
enum Plain {
    Alone,
}
const ONLY: u32 = One::Only as u32;
const CHAIN: [u8; 4] = [Chain::A as u8, Chain::B as u8, Chain::C as u8, Chain::D as u8];
const ALONE: usize = Plain::Alone as usize;
static TABLE: [i64; One::Only as usize] = [One::Only as i64; ONLY as usize];
type Counted = [u32; {
    let x = 2;
    x + 5
}];

fn number(of: One) -> i8 {
    of as i8
}
fn chained(of: Chain) -> u64 {
    of as u64
}

fn main() {
    println!("{ONLY} {CHAIN:?} {ALONE} {}", TABLE.len());
    println!("{} {}", number(One::Only), TABLE[3]);
    println!("{} {}", chained(Chain::B), chained(Chain::D));
    let counted: Counted = [1; 7];
    println!("{}", counted.iter().sum::<u32>());
}
