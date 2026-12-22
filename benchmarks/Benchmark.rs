use std::collections::HashMap;
use std::time::Instant;

struct Body {
    x: f64,
    y: f64,
    z: f64,
    vx: f64,
    vy: f64,
    vz: f64,
    mass: f64,
}

struct Tree {
    left: Option<Box<Tree>>,
    right: Option<Box<Tree>>,
}

impl Tree {
    fn get_count(&self) -> i64 {
        1 + self.left.as_ref().map_or(0, |tree| tree.get_count()) + self.right.as_ref().map_or(0, |tree| tree.get_count())
    }
}

trait Shape {
    fn get_area(&self) -> f64;
}

struct Circle {
    radius: f64,
}

struct Square {
    side: f64,
}

impl Shape for Circle {
    fn get_area(&self) -> f64 {
        self.radius * self.radius * 3.0
    }
}

impl Shape for Square {
    fn get_area(&self) -> f64 {
        self.side * self.side
    }
}

fn make_tree(depth: i32) -> Box<Tree> {
    if depth == 0 {
        return Box::new(Tree { left: None, right: None });
    }
    Box::new(Tree { left: Some(make_tree(depth - 1)), right: Some(make_tree(depth - 1)) })
}

fn get_next(state: u64) -> u64 {
    state.wrapping_mul(6364136223846793005).wrapping_add(1442695040888963407)
}

fn make_body(x: f64, y: f64, z: f64, vx: f64, vy: f64, vz: f64, mass: f64) -> Body {
    Body { x, y, z, vx, vy, vz, mass }
}

fn run_bodies() -> i64 {
    let mut bodies = [
        make_body(0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 39.47),
        make_body(4.84, -1.16, -0.10, 0.60, 2.81, -0.02, 0.037),
        make_body(8.34, 4.12, -0.40, -1.01, 1.82, 0.008, 0.011),
        make_body(12.89, -15.11, -0.22, 1.08, 0.86, -0.01, 0.0017),
        make_body(15.37, -25.91, 0.17, 0.97, 0.59, -0.03, 0.002),
    ];
    for _ in 0..5000000 {
        for i in 0..5 {
            for j in i + 1..5 {
                let dx = bodies[i].x - bodies[j].x;
                let dy = bodies[i].y - bodies[j].y;
                let dz = bodies[i].z - bodies[j].z;
                let square = dx * dx + dy * dy + dz * dz;
                let force = 0.01 / (square * square.sqrt());
                bodies[i].vx -= dx * bodies[j].mass * force;
                bodies[i].vy -= dy * bodies[j].mass * force;
                bodies[i].vz -= dz * bodies[j].mass * force;
                bodies[j].vx += dx * bodies[i].mass * force;
                bodies[j].vy += dy * bodies[i].mass * force;
                bodies[j].vz += dz * bodies[i].mass * force;
            }
        }
        for body in bodies.iter_mut() {
            body.x += 0.01 * body.vx;
            body.y += 0.01 * body.vy;
            body.z += 0.01 * body.vz;
        }
    }
    (bodies[0].x * 1000.0) as i64
}

fn run_sieve() -> i64 {
    let limit: usize = 50000000;
    let mut marks = vec![1u8; limit + 1];
    let mut count = 0;
    for i in 2..=limit {
        if marks[i] == 0 {
            continue;
        }
        count += 1;
        let mut j = i * i;
        while j <= limit {
            marks[j] = 0;
            j += i;
        }
    }
    count
}

fn run_matrix() -> i64 {
    let size = 600;
    let mut a = Vec::new();
    let mut b = Vec::new();
    let mut c = vec![0.0f64; size * size];
    for i in 0..size * size {
        a.push((i % 7) as f64);
        b.push((i % 5) as f64);
    }
    for i in 0..size {
        for k in 0..size {
            let factor = a[i * size + k];
            for j in 0..size {
                c[i * size + j] += factor * b[k * size + j];
            }
        }
    }
    c[size * size - 1] as i64
}

fn run_trees() -> i64 {
    (0..20).map(|_| make_tree(17).get_count()).sum()
}

fn run_sort() -> i64 {
    let mut items = Vec::new();
    let mut state = 1u64;
    for _ in 0..5000000 {
        state = get_next(state);
        items.push(state >> 20);
    }
    items.sort_unstable();
    (items[2500000] % 1000000007) as i64
}

fn run_map() -> i64 {
    let mut map: HashMap<u64, u64> = HashMap::new();
    let mut state = 1u64;
    for _ in 0..5000000 {
        state = get_next(state);
        *map.entry((state >> 40) % 1000000).or_insert(0) += 1;
    }
    map.len() as i64
}

fn run_text() -> i64 {
    let mut map: HashMap<String, i64> = HashMap::new();
    let mut state = 1u64;
    for _ in 0..2000000 {
        state = get_next(state);
        *map.entry(format!("key{}", (state >> 40) % 100000)).or_insert(0) += 1;
    }
    map.len() as i64
}

fn run_virtual() -> i64 {
    let mut shapes: Vec<Box<dyn Shape>> = Vec::new();
    for i in 0..1000 {
        if i % 3 == 0 {
            shapes.push(Box::new(Circle { radius: (i % 10) as f64 }));
        } else {
            shapes.push(Box::new(Square { side: (i % 10) as f64 }));
        }
    }
    let mut total = 0.0;
    for _ in 0..100000 {
        for shape in shapes.iter() {
            total += shape.get_area();
        }
    }
    total as i64
}

fn measure(name: &str, action: fn() -> i64) {
    let mut best = f64::MAX;
    let mut output = 0;
    for _ in 0..3 {
        let start = Instant::now();
        output = action();
        best = best.min(start.elapsed().as_secs_f64() * 1000.0);
    }
    println!("{} {:.1} {}", name, best, output);
}

fn main() {
    measure("bodies", run_bodies);
    measure("sieve", run_sieve);
    measure("matrix", run_matrix);
    measure("trees", run_trees);
    measure("sort", run_sort);
    measure("map", run_map);
    measure("text", run_text);
    measure("virtual", run_virtual);
}
