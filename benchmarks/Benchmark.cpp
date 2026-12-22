#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

struct body
{
	double x, y, z, vx, vy, vz, mass;
};

struct tree
{
	std::unique_ptr<tree> left;
	std::unique_ptr<tree> right;

	long long get_count() const
	{
		return 1 + (left ? left->get_count() : 0) + (right ? right->get_count() : 0);
	}
};

struct shape
{
	virtual ~shape() = default;
	virtual double get_area() const = 0;
};

struct circle : shape
{
	double radius;

	explicit circle(double radius) : radius(radius)
	{
	}

	double get_area() const override
	{
		return radius * radius * 3.0;
	}
};

struct square : shape
{
	double side;

	explicit square(double side) : side(side)
	{
	}

	double get_area() const override
	{
		return side * side;
	}
};

std::unique_ptr<tree> make_tree(int depth)
{
	std::unique_ptr<tree> output = std::make_unique<tree>();
	if (depth > 0)
	{
		output->left = make_tree(depth - 1);
		output->right = make_tree(depth - 1);
	}

	return output;
}

std::uint64_t get_next(std::uint64_t state)
{
	return state * 6364136223846793005ull + 1442695040888963407ull;
}

long long run_bodies()
{
	body bodies[] = {{0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 39.47}, {4.84, -1.16, -0.10, 0.60, 2.81, -0.02, 0.037},
		{8.34, 4.12, -0.40, -1.01, 1.82, 0.008, 0.011}, {12.89, -15.11, -0.22, 1.08, 0.86, -0.01, 0.0017},
		{15.37, -25.91, 0.17, 0.97, 0.59, -0.03, 0.002}};

	for (int step = 0; step < 5000000; ++step)
	{
		for (int i = 0; i < 5; ++i)
		{
			for (int j = i + 1; j < 5; ++j)
			{
				double dx = bodies[i].x - bodies[j].x;
				double dy = bodies[i].y - bodies[j].y;
				double dz = bodies[i].z - bodies[j].z;
				double square = dx * dx + dy * dy + dz * dz;
				double force = 0.01 / (square * std::sqrt(square));
				bodies[i].vx -= dx * bodies[j].mass * force;
				bodies[i].vy -= dy * bodies[j].mass * force;
				bodies[i].vz -= dz * bodies[j].mass * force;
				bodies[j].vx += dx * bodies[i].mass * force;
				bodies[j].vy += dy * bodies[i].mass * force;
				bodies[j].vz += dz * bodies[i].mass * force;
			}
		}

		for (body& item : bodies)
		{
			item.x += 0.01 * item.vx;
			item.y += 0.01 * item.vy;
			item.z += 0.01 * item.vz;
		}
	}

	return static_cast<long long>(bodies[0].x * 1000.0);
}

long long run_sieve()
{
	const long long limit = 50000000;
	std::vector<std::uint8_t> marks(limit + 1, 1);
	long long count = 0;

	for (long long i = 2; i <= limit; ++i)
	{
		if (!marks[i])
		{
			continue;
		}

		++count;

		for (long long j = i * i; j <= limit; j += i)
		{
			marks[j] = 0;
		}
	}

	return count;
}

long long run_matrix()
{
	const std::size_t size = 600;
	std::vector<double> a, b, c(size * size, 0.0);

	for (std::size_t i = 0; i < size * size; ++i)
	{
		a.push_back(static_cast<double>(i % 7));
		b.push_back(static_cast<double>(i % 5));
	}

	for (std::size_t i = 0; i < size; ++i)
	{
		for (std::size_t k = 0; k < size; ++k)
		{
			double factor = a[i * size + k];

			for (std::size_t j = 0; j < size; ++j)
			{
				c[i * size + j] += factor * b[k * size + j];
			}
		}
	}

	return static_cast<long long>(c[size * size - 1]);
}

long long run_trees()
{
	long long total = 0;

	for (int i = 0; i < 20; ++i)
	{
		total += make_tree(17)->get_count();
	}

	return total;
}

long long run_sort()
{
	std::vector<std::uint64_t> items;
	std::uint64_t state = 1;

	for (int i = 0; i < 5000000; ++i)
	{
		state = get_next(state);
		items.push_back(state >> 20);
	}

	std::sort(items.begin(), items.end());

	return static_cast<long long>(items[2500000] % 1000000007);
}

long long run_map()
{
	std::unordered_map<std::uint64_t, std::uint64_t> map;
	std::uint64_t state = 1;

	for (int i = 0; i < 5000000; ++i)
	{
		state = get_next(state);
		++map[(state >> 40) % 1000000];
	}

	return static_cast<long long>(map.size());
}

long long run_text()
{
	std::unordered_map<std::string, long long> map;
	std::uint64_t state = 1;

	for (int i = 0; i < 2000000; ++i)
	{
		state = get_next(state);
		++map["key" + std::to_string((state >> 40) % 100000)];
	}

	return static_cast<long long>(map.size());
}

long long run_virtual()
{
	std::vector<std::unique_ptr<shape>> shapes;

	for (int i = 0; i < 1000; ++i)
	{
		if (i % 3 == 0)
		{
			shapes.push_back(std::make_unique<circle>(i % 10));
		}
		else
		{
			shapes.push_back(std::make_unique<square>(i % 10));
		}
	}

	double total = 0;

	for (int i = 0; i < 100000; ++i)
	{
		for (const std::unique_ptr<shape>& item : shapes)
		{
			total += item->get_area();
		}
	}

	return static_cast<long long>(total);
}

void measure(const char* name, long long (*action)())
{
	double best = 1e9;
	long long output = 0;

	for (int i = 0; i < 3; ++i)
	{
		std::chrono::steady_clock::time_point start = std::chrono::steady_clock::now();
		output = action();
		best = std::min(best, std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count());
	}

	std::printf("%s %.1f %lld\n", name, best, output);
}

int main()
{
	measure("bodies", run_bodies);
	measure("sieve", run_sieve);
	measure("matrix", run_matrix);
	measure("trees", run_trees);
	measure("sort", run_sort);
	measure("map", run_map);
	measure("text", run_text);
	measure("virtual", run_virtual);

	return 0;
}
