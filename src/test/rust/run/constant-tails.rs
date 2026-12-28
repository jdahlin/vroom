/* rust-run-edition: 2021 */
/* a constant reference to a struct that ends in a slice or an object: its
   length or table is that of the struct's last field */
#[repr(C)]
struct Aligned<B: ?Sized, T> { align: [T; 0], bytes: B }
struct Pair<T: ?Sized> { a: u16, b: T }
trait Shape { fn sides(&self) -> u8; }
trait Named: Shape { fn name(&self) -> u8 { 2 } }
impl Shape for u8 { fn sides(&self) -> u8 { *self } }
impl Named for u8 {}
static ALIGNED: &Aligned<[u8], u32> = &Aligned { align: [], bytes: *b"hello\0abc" };
static SLICE: &Pair<[u8]> = &Pair { a: 7, b: [4, 5, 6] };
static NESTED: &Pair<Pair<[u8]>> = &Pair { a: 1, b: Pair { a: 2, b: [4, 5] } };
static OBJECT: &Pair<dyn Shape + Sync> = &Pair { a: 8, b: 9u8 };
const NAMED: &Pair<dyn Named> = &Pair { a: 1, b: 5u8 };
const ABOVE: &Pair<dyn Shape> = NAMED;
const MAYBE: Option<&Pair<[u16]>> = Some(&Pair { a: 7, b: [1, 2, 3] });
const BLOCK: &Pair<[u8]> = { let p: &Pair<[u8]> = &Pair { a: 1, b: [1, 2, 3] }; p };
fn main() {
    println!("{} {} {}", ALIGNED.bytes.len(), ALIGNED.bytes[8], ALIGNED.align.len());
    println!("{}", ALIGNED as *const _ as *const u8 as usize % 4);
    println!("{} {} {}", SLICE.a, SLICE.b.len(), SLICE.b[2]);
    println!("{} {} {}", NESTED.b.a, NESTED.b.b.len(), NESTED.b.b[1]);
    println!("{} {}", OBJECT.a, OBJECT.b.sides());
    println!("{} {}", NAMED.b.name(), NAMED.b.sides());
    println!("{} {}", ABOVE.a, ABOVE.b.sides());
    println!("{} {}", MAYBE.unwrap().b.len(), BLOCK.b.len());
}
