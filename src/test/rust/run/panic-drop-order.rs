/* rust-run-needs: newer std */
/* rust-run-edition: 2024 */
/* a destructor that panics: what its value has left goes first, then what is
   around it */
use std::cell::RefCell;
thread_local!(static L: RefCell<Vec<u32>> = RefCell::new(Vec::new()));
struct D(u32);
impl Drop for D { fn drop(&mut self) { L.with(|l| l.borrow_mut().push(self.0)); if self.0 >= 100 { self.0 = 0; panic!() } } }
struct P(D, D, D);
struct Q(D, D); impl Drop for Q { fn drop(&mut self) { L.with(|l| l.borrow_mut().push(50)); if self.0.0 == 7 { panic!() } } }
fn show(n: &str, f: impl FnOnce()) { let r = std::panic::catch_unwind(std::panic::AssertUnwindSafe(f)).is_ok(); L.with(|l| println!("{n}: {r} {:?}", l.borrow_mut().drain(..).collect::<Vec<_>>())); }
fn give(d: D) -> D { d }
fn stop() { panic!() }
fn main() { std::panic::set_hook(Box::new(|_| {}));
  show("array", || { let _a = D(1); let _x = [D(2), D(100), D(3)]; });
  show("array between", || { let _a = D(1); let _x = [D(100), D(2), D(3)]; let _b = D(4); });
  show("inner block", || { let _a = D(1); { let _b = D(5); let _x = [D(100), D(2), D(3)]; } let _c = D(4); });
  show("struct", || { let _a = D(1); let _x = P(D(2), D(100), D(3)); });
  show("struct moved", || { let _a = D(1); let x = P(D(2), D(100), D(3)); drop(x.0); });
  show("array moved", || { let _a = D(1); let x = [D(2), D(100), D(3)]; let [_y, _, _] = x; });
  show("array moved 2", || { let _a = D(1); let x = [D(2), D(3), D(100)]; let [_y, _, _] = x; });
  show("array maybe", || { let _a = D(1); let x = [D(100), D(3), D(4)]; if std::hint::black_box(false) { let [_y, _, _] = x; } });
  show("own drop", || { let _a = D(1); let _x = Q(D(7), D(8)); });
  show("own drop part", || { let _a = D(1); let _x = Q(D(100), D(8)); });
  show("box", || { let _a = D(1); let _x = Box::new([D(100), D(8)]); });
  show("box moved", || { let _a = D(1); let x = Box::new((D(100), D(8))); let _y = x.1; });
  show("vec", || { let _a = D(1); let _x = vec![D(100), D(8)]; });
  show("temporary", || { let _a = D(1); [D(2), D(100), D(3)]; let _b = D(4); });
  show("argument", || { let _a = D(1); fn f(_x: [D; 2], _y: D) { let _z = D(9); } f([D(100), D(2)], D(3)); });
  show("return", || { let _a = D(1); let _x = [D(100), D(2)]; if std::hint::black_box(true) { return; } let _b = D(3); });
  show("break", || { let _a = D(1); for _ in 0..2 { let _b = D(5); let _x = [D(100), D(2)]; break; } });
  show("assign", || { let _a = D(1); let mut x = [D(100), D(2)]; let _b = D(5); x = [D(3), D(4)]; let _ = &x; });
  show("assign part", || { let _a = D(1); let mut x = P(D(100), D(2), D(3)); let _b = D(5); x.0 = give(D(4)); let _ = &x; });
  show("tuple nested", || { let _a = D(1); let _x = ([D(100), D(2)], D(3), [D(4), D(5)]); });
  show("tuple nested moved", || { let _a = D(1); let x = ([D(100), D(2)], D(3), [D(4), D(5)]); drop(x.1); });
  show("option", || { let _a = D(1); let _x = Some([D(100), D(2)]); });
  show("tail", || { let _a = D(1); let _x = [D(100), D(2)]; std::hint::black_box(give(D(3))).0; });
  show("match", || { let _a = D(1); match [D(100), D(2), D(6)] { [_, _x, _] => { let _b = D(5); } } });
  show("closure", || { let a = D(1); let x = [D(100), D(2)]; let f = move || { let _ = (&a, &x); }; f(); });
  show("before a move", || { let v = [[D(1)], [D(2)]]; stop(); let [_x, _] = v; });
  show("whole in a tuple", || { let v = (D(100), [D(1), D(2), D(3)], D(4)); if std::hint::black_box(false) { let [_, _x, _] = v.1; stop(); } });
  show("assigned in a loop", || { let mut v = (D(100), [D(1), D(2)]); for _ in 0..1 { v = (D(5), [D(6), D(7)]); } let [_x, _] = v.1; });
  for c in [false, true] { let c = std::hint::black_box(c);
  show("moved or not", || { let _ = std::panic::catch_unwind(|| { let a = [D(3), D(4), D(5)]; if c { let [_x, _, _] = a; panic!(); } let _q = &a; panic!(); }); });
  }
}
