#include "physics/Sphere.h"

#include <iostream>
#include <limits>

#define CHECK(condition, message) \
	do { if (!(condition)) { std::cerr << "FAIL: " << message << '\n'; return 1; } } while (false)

int main()
{
	const Sphere origin{{0.0f, 0.0f, 0.0f}, 1.0f};
	const Sphere touching{{2.0f, 0.0f, 0.0f}, 1.0f};
	const Sphere separated{{2.25f, 0.0f, 0.0f}, 1.0f};
	const Sphere point{{1.0f, 0.0f, 0.0f}, 0.0f};
	CHECK(origin.intersects(touching) && touching.intersects(origin), "sphere touching and symmetry");
	CHECK(!origin.intersects(separated) && origin.intersects(point), "sphere separation and point touching");
	const float max = std::numeric_limits<float>::max();
	const Sphere high{{max, max, 0.0f}, max};
	const Sphere across{{-max, max, 0.0f}, max};
	const Sphere diagonal{{-max, -max, 0.0f}, max};
	CHECK(high.intersects(across) && across.intersects(high), "extreme touching spheres");
	CHECK(!high.intersects(diagonal) && !diagonal.intersects(high), "extreme separated spheres");
	const float tiny = std::numeric_limits<float>::min();
	const Sphere small{{0.0f, 0.0f, 0.0f}, tiny};
	const Sphere smallSeparated{{4.0f * tiny, 0.0f, 0.0f}, tiny};
	CHECK(!small.intersects(smallSeparated), "tiny separated spheres do not underflow");

	const AABB box{{-1.0f, -1.0f, -1.0f}, {1.0f, 1.0f, 1.0f}};
	CHECK(intersects_aabb_sphere(box, Sphere{{2.0f, 0.0f, 0.0f}, 1.0f}), "box face touching");
	CHECK(!intersects_aabb_sphere(box, Sphere{{1.4f, 1.4f, 0.0f}, 0.5f}), "box corner miss");
	CHECK(intersects_aabb_sphere(box, Sphere{{1.0f, 1.0f, 1.0f}, 0.0f}), "point on box corner");
	const AABB farPoint{{-max, max, 0.0f}, {-max, max, 0.0f}};
	const AABB touchingPoint{{0.0f, max, 0.0f}, {0.0f, max, 0.0f}};
	CHECK(!intersects_aabb_sphere(farPoint, high), "extreme box and sphere separated");
	CHECK(intersects_aabb_sphere(touchingPoint, high), "extreme box and sphere touching");
	const AABB smallPoint{{4.0f * tiny, 0.0f, 0.0f}, {4.0f * tiny, 0.0f, 0.0f}};
	CHECK(!intersects_aabb_sphere(smallPoint, small), "tiny box and sphere separated");

	const Sphere negative{{0.0f, 0.0f, 0.0f}, -1.0f};
	CHECK(negative.intersects(origin) && intersects_aabb_sphere(box, negative), "legacy negative-radius behavior retained");
	const AABB reversed{{1.0f, 0.0f, 0.0f}, {-1.0f, 0.0f, 0.0f}};
	CHECK(intersects_aabb_sphere(reversed, origin), "legacy reversed box behavior retained");
	const float nan = std::numeric_limits<float>::quiet_NaN();
	CHECK(!origin.intersects(Sphere{{nan, 0.0f, 0.0f}, 1.0f}), "legacy non-finite sphere behavior retained");
	std::cout << "Sphere robustness checks passed.\n";
	return 0;
}
