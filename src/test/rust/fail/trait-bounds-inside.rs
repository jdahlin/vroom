/* rust-run-needs: core */
/* a trait's own bounds, supertraits and types, and what generics stand for if
   nothing says it, are well-formed */
#![feature(associated_type_defaults)]
#![allow(dead_code)]
struct IsCopy<T: Copy>(T);
trait AsksCopy<T: Copy> {}
trait Lacks<T>: AsksCopy<T> {}
trait Has<T: Copy>: AsksCopy<T> {}
trait OfSelf: AsksCopy<Self> {}
trait OfSizedSelf: Copy + AsksCopy<Self> {}
trait Types {
    type One;
    type Two = (IsCopy<Self::One>, bool);
    type Three = [u8];
    type Four: ?Sized = [u8];
    type Five: Copy = String;
    type Six: Copy;
    type Seven = IsCopy<Self::Six>;
}
struct Standard<T: Copy = String>(T);
struct Known<T = IsCopy<String>>(T);
struct Fine<T: ?Sized = str>(Box<T>);
struct Later<T = String>(T)
where
    T: Copy;

trait MayBe {
    type Is: ?Sized;
    fn is(&self) -> &Self::Is;
    fn copied(&self) -> Self::Is
    where
        Self::Is: Copy,
    {
        *self.is()
    }
    fn whole(self);
}
fn unsized_type<T: MayBe>(t: &T) {
    let x = *t.is();
}
fn unnamed(x: <u8 as MayBe>::Is) {}

fn main() {}
