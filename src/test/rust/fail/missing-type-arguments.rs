// a type written in a body without its arguments has its defaults, and those
// without one must be there; an impl for one type under two projections
struct One<T>(T);
struct Two<T, U = u8>(T, U);
fn made<T>() -> Option<T> { None }
fn main() {
    let _a: Option<u8> = made();
    let _b: One = One(1);
    let _c = made::<Two>();
    let _d = One(1);
    let _e: One<_> = One(2);
}
