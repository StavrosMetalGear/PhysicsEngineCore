#include "experimental/SimulationWorld.h"

#include <algorithm>
#include <iostream>

int main()
{
	using namespace physics::experimental;
	const float fixedStep = 1.0f / 60.0f;
	SimulationWorld world(1, fixedStep, {0.0f, -9.81f, 0.0f});
	const BodyId ball = world.addSphere({{0.0f, 3.0f, 0.0f}, {0.0f, 0.0f, 0.0f}, 0.5f});
	if (ball == invalidBodyId) return 1;
	double accumulator = 0.0;
	const double tickSeconds = static_cast<double>(world.configuration().fixedStepSeconds);
	unsigned int ticks = 0;
	SphereBody previous{};
	SphereBody current{};
	if (!world.getSphere(ball, current)) return 1;
	previous = current;
	for (int frame = 0; frame < 120; ++frame) {
		const double elapsed = tickSeconds * (frame % 2 == 0 ? 0.5 : 1.5);
		accumulator += elapsed;
		unsigned int stepsThisFrame = 0;
		while (accumulator >= tickSeconds && stepsThisFrame < 8) {
			previous = current;
			if (!world.step() || !world.getSphere(ball, current)) return 1;
			accumulator -= tickSeconds;
			++ticks;
			++stepsThisFrame;
		}
	}
	const double alpha = std::min(accumulator / tickSeconds, 1.0);
	const double renderHeight = previous.position[1] +
		(static_cast<double>(current.position[1]) - previous.position[1]) * alpha;
	std::cout << "After " << ticks << " ticks: height=" << current.position[1] << " m, vertical speed="
			  << current.velocity[1] << " m/s, interpolated height=" << renderHeight << " m\n";
	if (ticks != 120 || current.position[1] != 0.5f || current.velocity[1] != 0.0f) return 1;
	return 0;
}
