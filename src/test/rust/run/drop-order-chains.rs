/* The order destructors run in: let chains (edition 2024), a tail, a guard and
   a panic among operands. */
/* rust-run-needs: newer std */
/* rust-run-edition: 2024 */
use std::cell::RefCell;
struct D<'a, T>(u32, T, &'a RefCell<Vec<u32>>);
impl<T> Drop for D<'_, T> { fn drop(&mut self) { self.2.borrow_mut().push(self.0) } }
fn main() {
    let log = RefCell::new(vec![]);
    let l = &log;
    let show = |name: &str| println!("{name}: {:?}", log.replace(vec![]));
    macro_rules! d { ($n:expr, $v:expr) => { D($n, $v, l) }; ($n:expr) => { D($n, (), l) } }
    {
        let 0 = d!(1, 0).1 else { return }; l.borrow_mut().push(2);
    }
    show("let-else field");
    {
        let 1 = d!(1, 0).1 else { l.borrow_mut().push(2); show("else"); return next(l, &show) }; }
}
fn next(l: &RefCell<Vec<u32>>, show: &dyn Fn(&str)) {
    macro_rules! d { ($n:expr, $v:expr) => { D($n, $v, l) }; ($n:expr) => { D($n, (), l) } }
    {
        if let Some(_) = d!(1, Some(1)).1 && let D(..) = d!(2) { l.borrow_mut().push(3); } l.borrow_mut().push(4);
    }
    show("chain yes");
    {
        if let Some(_) = d!(1, Some(1)).1 && let D(7, ..) = d!(2) { l.borrow_mut().push(3); } else { l.borrow_mut().push(5); } l.borrow_mut().push(4);
    }
    show("chain no");
    {
        if d!(1, true).1 && let D(..) = d!(2) && d!(6, true).1 { l.borrow_mut().push(3); } l.borrow_mut().push(4);
    }
    show("chain mixed");
    {
        if let Some(x) = Some(d!(1)) && x.0 == 2 { l.borrow_mut().push(3); } else { l.borrow_mut().push(5); } l.borrow_mut().push(4);
    }
    show("bound no");
    {
        while let Some(_) = d!(1, Some(1)).1 && let D(..) = d!(2) { l.borrow_mut().push(3); break; } l.borrow_mut().push(4);
    }
    show("while chain");
    {
        match d!(1, 1) { D(_, 1, _) if let D(..) = d!(2) && let D(8, ..) = d!(3) => {} _ => l.borrow_mut().push(4) } l.borrow_mut().push(5)
    }
    show("guard chain");
    {
        let _x = (d!(1, if let Some(_) = d!(2, Some(1)).1 { d!(3) } else { d!(4) }), &d!(5), d!(6)); l.borrow_mut().push(7);
    }
    show("tuple");
    {
        let x = { let a = d!(1); d!(2).0 + a.0 }; l.borrow_mut().push(x);
    }
    show("tail");
    {
        let _ = std::panic::catch_unwind(std::panic::AssertUnwindSafe(|| { (d!(4), &d!(5), d!(6), &d!(7), std::panic::panic_any(1)); }));
    }
    show("panic");
    {
        let x = if d!(1, true).1 { d!(2) } else { d!(3) }; l.borrow_mut().push(x.0 + 10);
    }
    show("if");
    {
        match d!(1).0 { n => l.borrow_mut().push(n + 10) }; l.borrow_mut().push(7);
    }
    show("match");
    {
        let None = Some(d!(1)) else { l.borrow_mut().push(2); show("else 2"); return }; }
}
