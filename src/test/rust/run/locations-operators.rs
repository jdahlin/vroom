/* Where an operator, an index and an overflow say they are. */
/* rust-run-needs: newer std */
use std::panic::Location;
struct A;
fn show(at: &Location) { println!("{}:{}", at.line(), at.column()); }
impl std::ops::Index<usize> for A { type Output=(); #[track_caller] fn index(&self,_:usize)->&(){ show(Location::caller()); &() } }
impl std::ops::IndexMut<usize> for A { #[track_caller] fn index_mut(&mut self,_:usize)->&mut (){ show(Location::caller()); Box::leak(Box::new(())) } }
impl std::ops::Add for A { type Output=(); #[track_caller] fn add(self,_:A){ show(Location::caller()); } }
impl std::ops::Neg for A { type Output=(); #[track_caller] fn neg(self){ show(Location::caller()); } }
fn main(){
  let mut a=A;
  a[0];
  (a)[0];
  a
   [1];
  a[2]=();
  a + A;
  -A;
  let v=vec![1];
  std::panic::set_hook(Box::new(|i|show(i.location().unwrap())));
  let _=std::panic::catch_unwind(||{ vec![1]
      [4]});
  let _=std::panic::catch_unwind(||{ [1,2]
      [std::hint::black_box(4)]});
}
