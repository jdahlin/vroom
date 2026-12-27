/* Unions: one field, read in unsafe, nothing to drop */
mod union_fields {
    union U { a: u32, b: f32 }
    pub fn main() {
        let u = U { a: 1, b: 2.0 };
        let v = U { };
        let w = U { a: 1 };
        let x = w.a;
        let y = &w.b;
        println!("{}", x);
    }
}
mod union_pattern {
    union U { a: u32, b: f32 }
    pub fn main() {
        let u = U { a: 1 };
        let U { a } = u;
        match u { U { a: 1 } => {}, _ => {} }
    }
}
fn main() {}
