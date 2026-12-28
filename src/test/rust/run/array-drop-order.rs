/* rust-run-needs: std */
/* rust-run-edition: 2021 */
/* An array is dropped from its first element on, but where some way to there
   moves a part of it.  Ways out of the same kind share their drops, and with
   them what may have been moved. */
use std::cell::RefCell;
use std::hint::black_box as bb;
thread_local!(static L: RefCell<Vec<u32>> = RefCell::new(Vec::new()));
struct D(u32);
impl Drop for D { fn drop(&mut self) { L.with(|l| l.borrow_mut().push(self.0)); } }
fn show(n: &str, f: impl FnOnce()) { f(); L.with(|l| println!("{n}: {:?}", l.borrow_mut().drain(..).collect::<Vec<_>>())); }
struct T { a: D, b: D, c: D }
fn main() {
    for c in [false, true] { let c = bb(c);
    println!("-- {c}");
    show("guard, diverges", || match [D(3), D(4)] { [_x, _y] if bb(false) => unreachable!(), _ => { let _a = D(2); } });
    show("guard, reaches", || match [D(3), D(4)] { [_x, _y] if c => { let _b = D(1); }, _ => { let _a = D(2); } });
    show("guard, one moved", || match [D(3), D(4), D(5)] { [_, _y, _] if c => { let _b = D(1); }, _ => { let _a = D(2); } });
    show("all moved", || match [D(3), D(4)] { [_x, _y] => { let _b = D(1); } });
    show("first moved", || match [D(3), D(4), D(5)] { [_x, ..] => { let _b = D(1); } });
    show("last moved", || match [D(3), D(4), D(5)] { [.., _x] => { let _b = D(1); } });
    show("middle moved", || match [D(3), D(4), D(5)] { [_, _x, _] => { let _b = D(1); } });
    show("let first", || { let a = [D(3), D(4), D(5)]; let [_x, _, _] = a; });
    show("let rest", || { let a = [D(3), D(4), D(5), D(6)]; let [_, _r @ .., _] = a; });
    show("let rest end", || { let a = [D(3), D(4), D(5), D(6)]; let [_, _, _r @ ..] = a; });
    show("if moved", || { let a = [D(3), D(4), D(5)]; if c { let [_x, _, _] = a; } });
    show("if moved, returns", || { let a = [D(3), D(4), D(5)]; if c { let [_x, _, _] = a; return; } let _z = D(9); });
    show("if moved, diverges", || { let a = [D(3), D(4), D(5)]; if bb(false) { let [_x, _, _] = a; panic!(); } let _z = D(9); });
    show("if whole", || { let a = [D(3), D(4), D(5)]; if c { drop(a); } });
    show("if either", || { let a = [D(3), D(4), D(5)]; if c { drop(a); } else { let [_, x, _] = a; drop(x); } });
    show("again", || { let mut a = [D(3), D(4)]; if c { let [_x, _] = a; } a = [D(5), D(6)]; let _ = &a; });
    show("again whole", || { let mut a = [D(3), D(4)]; { let [_x, _] = a; } a = [D(5), D(6)]; let _ = &a; });
    show("loop", || { for i in 0..3 { let a = [D(3 + 10 * i), D(4 + 10 * i)]; if i == 1 { let [_x, _] = a; } } });
    show("loop break", || { let a = [D(3), D(4)]; loop { if c { let [_x, _] = a; break; } if !c { break; } } });
    show("struct", || { let t = T { a: D(1), b: D(2), c: D(3) }; if c { drop(t.b); } });
    show("struct moved", || { let t = T { a: D(1), b: D(2), c: D(3) }; drop(t.b); });
    show("struct a", || { let t = T { a: D(1), b: D(2), c: D(3) }; drop(t.a); });
    show("tuple", || { let t = (D(1), D(2), D(3)); if c { drop(t.1); } });
    show("in tuple", || { let t = (D(1), [D(2), D(3)], D(4)); if c { let [_x, _] = t.1; } });
    show("in tuple moved", || { let t = (D(1), [D(2), D(3)], D(4)); let [_x, _] = t.1; });
    show("in tuple other", || { let t = (D(1), [D(2), D(3)], D(4)); drop(t.0); });
    show("nested", || { let t = [[D(1), D(2)], [D(3), D(4)]]; let [[_x, _], _] = t; });
    show("nested if", || { let t = [[D(1), D(2)], [D(3), D(4)]]; if c { let [[_x, _], _] = t; } });
    show("param", || { fn f([_x, _, _]: [D; 3]) {} f([D(1), D(2), D(3)]); });
    show("param if", || { fn f(a: [D; 3], c: bool) { if c { let [_x, _, _] = a; } } f([D(1), D(2), D(3)], c); });
    show("enum", || { let a = Some([D(1), D(2), D(3)]); if let Some([_x, _, _]) = a { let _b = D(9); } });
    show("enum if", || { let a = Some([D(1), D(2), D(3)]); if c { if let Some([_x, _, _]) = a { let _b = D(9); } } });
    show("enum guard", || match Some((D(1), D(2))) { Some((_x, _)) if c => { let _b = D(8); }, _ => { let _b = D(9); } });
    show("enum none", || { let a = (D(1), D(2)); let r = Some(a); if let Some((_, _y)) = r { let _b = D(8); } });
    show("temp", || { if let [_x, _, _] = [D(1), D(2), D(3)] { let _b = D(9); } });
    show("closure", || { let a = [D(3), D(4)]; let f = move || { let [_x, _] = a; }; f(); });
    show("closure if", || { let a = [D(3), D(4)]; let f = move || { if c { let [_x, _] = a; } }; f(); });
    show("break value", || { let a = [D(3), D(4)]; let _r = 'l: { if c { let [x, _] = a; break 'l x; } D(7) }; });
    show("maybe set", || { let a; if c { a = [D(3), D(4)]; let _ = &a; } });
    show("set then moved", || { let a; if c { a = [D(3), D(4)]; let [_x, _] = a; } });
    show("one two", || { let a = [D(3), D(4), D(5)]; if c { let [_x, _, _] = a; } else { let [_, _, _z] = a; } });
    show("shared return", || { let a = [D(3), D(4), D(5)]; if bb(false) { let [_, _x, _] = a; return; } if c { return; } let _z = D(9); });
    show("shared return guard", || { let a = [D(3), D(4), D(5)]; if c { match a { [_, _x, _] if bb(false) => return, _ => {} } } else { return; } });
    show("shared question mark", || { let _: Option<()> = (|| { let a = [D(3), D(4), D(5)]; if c { None::<()>?; } let [_x, _, _] = a; None::<()>?; Some(()) })(); });
    show("shared break", || { 'l: { let a = [D(3), D(4), D(5)]; if c { break 'l; } if bb(true) { break 'l; } let [_x, _, _] = a; break 'l; } });
    show("other break", || { 'l: { 'k: { let a = [D(3), D(4), D(5)]; if c { break 'k; } if bb(true) { break 'l; } let [_x, _, _] = a; break 'l; } } });
    show("shared continue", || { for i in 0..2 { let a = [D(3), D(4), D(5)]; if i == 0 || c { continue; } let [_x, _, _] = a; continue; } });
    show("nested", || { let a = [[D(3), D(4)], [D(5), D(6)]]; if c { let [[_x, _], _] = a; } else { let [_, [_y, _]] = a; } });
    show("nested, returns", || { let a = [[D(3), D(4)], [D(5), D(6)]]; if c { let [[_x, _], _] = a; } else { let [_, [_y, _]] = a; return; } });
    show("in a tuple", || { let a = (D(1), [D(3), D(4)], D(5)); if bb(false) { let [_x, _] = a.1; return; } let _z = D(9); });
    }
}
