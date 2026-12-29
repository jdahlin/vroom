/* rust-run-needs: newer std */
/* f16: its arithmetic, conversions, constants and library */
#![feature(f16)]
use std::hint::black_box as b;
fn main(){
    let list: [f16; 9] = [0.1, 1.5, -2.25, 65504.0, 6e-8, 1e-5, f16::INFINITY, -0.0, 3.0];
    for x in list { for y in list {
        let (x,y)=(b(x),b(y));
        println!("{x:?} {y:?} {:?} {:?} {:?} {:?} {:?} {} {} {:?}", x+y, x-y, x*y, x/y, x%y, x<y, x==y, x.partial_cmp(&y));
        println!("{:?} {:?} {:?} {:?}", x.max(y), x.min(y), x.copysign(y), x.total_cmp(&y));
    }}
    for x in list { let x=b(x);
        println!("{} {} {} {} {} {} {}", x as i32, x as u8, x as f32, x as f64, x as i128, -x, x.abs());
        println!("{:?} {:?} {:?} {:?} {:?} {:x} {:e}", x.sqrt(), x.floor(), x.sin(), x.powi(2), x.mul_add(x, 1.0), x.to_bits(), x);
    }
    // every half through f32, f64 and back
    let mut wrong=0; let mut sum=0u64;
    for i in 0..=u16::MAX { let x=f16::from_bits(b(i)); let s=x as f32; let d=x as f64;
        if x.is_nan() { continue; } { wrong += (s as f16 != x) as u32 + (d as f16 != x) as u32; }
        sum=sum.wrapping_mul(31).wrapping_add(s.to_bits() as u64); sum=sum.wrapping_mul(31).wrapping_add(d.to_bits()); }
    println!("{wrong} {sum}");
    let mut sum=0u64; let mut x=1u64;
    for _ in 0..20000 { x=x.wrapping_mul(6364136223846793005).wrapping_add(1442695040888963407);
        let e=1000+(x>>58); let d=f64::from_bits((x<<20>>12)|e<<52|x&1<<63);
        sum=sum.wrapping_mul(31).wrapping_add((d as f16).to_bits() as u64);
        sum=sum.wrapping_mul(31).wrapping_add((d as f32 as f16).to_bits() as u64);
        sum=sum.wrapping_mul(31).wrapping_add((x as i32 as f16).to_bits() as u64); }
    println!("{sum}");
    const C: f16 = 1.0/3.0; const D: f16 = -C*2.0 + 7 as f16; static T:[f16;2]=[C,-1.0];
    println!("{C:?} {D:?} {T:?} {:?} {}", "1.1".parse::<f16>(), std::any::type_name::<f16>());
    match b(1.5f16) { 1.5 => println!("y"), _ => println!("n") }
    match b(1.5f16) { 1.0..=2.0 => println!("y"), _ => println!("n") }
    println!("{} {} {} {}", f16::MAX, f16::MIN_POSITIVE, f16::EPSILON, f16::from(3u8));
    println!("{:?}", 70000 as f16);
}
