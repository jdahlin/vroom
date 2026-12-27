/* rust-run-needs: newer std */
/* rust-run-edition: 2021 */
/* What is written and not asked for: the bounds in an alias, those that a trait
   has of a type which its own supertrait gives, and casts between objects that
   have auto traits only */

trait Kept {
    type Type;
}
impl<T> Kept for Option<T> {
    type Type = T;
}
/* (no T: Kept here) */
type Of<T> = <T as Kept>::Type;

fn doubled(x: Of<Option<u32>>) -> Of<Option<u32>> {
    x * 2
}

trait Size {
    fn size(&self) -> usize;
}
impl Size for u16 {
    fn size(&self) -> usize {
        2
    }
}
trait Service {
    type Answer: Size;
    fn answer(&self) -> usize;
}
/* (`dyn Size` is no `Size` that has a size itself: it is the impl's to say) */
trait Fixed: Service<Answer = u16> {}
struct One;
impl Service for One {
    type Answer = u16;
    fn answer(&self) -> usize {
        5
    }
}
impl Fixed for One {}

struct Holds(&'static dyn Asks);
trait Asks {
    type Type: Takes<Self>
    where
        Self: Sized;
    fn ask(&self) -> usize;
}
trait Takes<T> {}
impl Takes<One> for u8 {}
impl Asks for One {
    type Type = u8;
    fn ask(&self) -> usize {
        7
    }
}

fn other<'a>(x: *mut (dyn Send + 'a)) -> *mut (dyn Sync + 'a) {
    x as _
}

fn main() {
    let fixed: &dyn Fixed = &One;
    let mut value = 3u32;
    let from: *mut (dyn Send) = &mut value;
    let to = other(from);
    let is_right = doubled(4) == 8
        && fixed.answer() == 5
        && Holds(&One).0.ask() == 7
        && std::ptr::addr_eq(from, to)
        && 1u16.size() == 2;
    std::process::exit(!is_right as i32);
}
