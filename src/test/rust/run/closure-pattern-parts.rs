/* rust-run-needs: std */
/* rust-run-edition: 2021 */
/* reference.types.closure.capture.precision: a pattern in a closure takes only
   the parts that it names, and the others are free */
#[derive(Debug)]
struct P(String, String, u32);
enum One {
    A { x: u32, y: String },
}
struct Q<'a> {
    p: &'a mut P,
    n: u32,
}
fn main() {
    let mut p = P("a".into(), "b".into(), 3);
    {
        let mut c = || {
            let P(ref mut a, _, n) = p;
            a.push('x');
            n
        };
        let q = &p.1;
        println!("{} {}", q, c());
    }
    {
        let c = || {
            let P(ref a, ref b, _) = p;
            a.len() + b.len()
        };
        p.2 += 0;
        println!("{}", c());
    }
    let o = One::A {
        x: 5,
        y: "yy".into(),
    };
    let c = || match o {
        One::A { x, ref y } => x as usize + y.len(),
    };
    println!("{}", c());
    let c = || match o {
        One::A { .. } => 1,
    };
    println!("{}", c());
    let mut s = P("s".into(), "t".into(), 9);
    let mut q = Q { p: &mut s, n: 4 };
    {
        let mut c = || {
            let Q { p: P(a, b, _), n } = &mut q;
            a.push('1');
            b.push('2');
            *n += 1;
        };
        c();
    }
    {
        let mut c = || {
            let Q { ref mut p, .. } = q;
            p.2 += 1;
        };
        let n = &q.n;
        c();
        println!("{n}");
    }
    println!("{:?} {}", q.p, q.n);
    let t = ((1u8, String::from("in")), 2u64);
    let c = || {
        let ((a, ref b), z) = t;
        a as u64 + b.len() as u64 + z
    };
    println!("{}", c());
    let c = || if let ((1, ref b), 2) = t { b.len() } else { 0 };
    println!("{}", c());
    let arr = [String::from("x"), String::from("yy")];
    let c = || {
        let [ref a, ref b] = arr;
        a.len() + b.len()
    };
    println!("{}", c());
}
