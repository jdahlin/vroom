/* An argument's `&mut` is a shared borrow until the call: what may not be
   changed at all is not also said to be lent (E0596 alone). */
fn change<'a>(_: &'a mut ()) {}
fn an_argument<'a>(x: &'a (u8, &'a mut ())) {
    let kept = &x;
    change(x.1);
    let _ = kept.0;
}
fn a_borrow<'a>(x: &'a (u8, &'a mut ())) {
    let kept = &x;
    let _changed = &mut *x.1;
    let _ = kept.0;
}

fn main() {}
