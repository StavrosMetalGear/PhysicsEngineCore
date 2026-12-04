#pragma once

// Host-side reader for the Phase 23 Milestone M1 street segment (assets/street/street_segment.glb).
// Written for this repository with the C++17 standard library only. It reads the GLB container and
// the JSON chunk (nodes, meshes, accessor min/max); it never reads the binary buffer, so vertices,
// indices, materials and textures are ignored. The asset convention is documented in
// assets/street/README.md.
//
// Limits (stated, not hidden):
// - Every mesh node is represented only by its axis-aligned bounds: translation + scale * the
//   POSITION accessor min/max. The loader does not verify that a mesh is a cuboid.
// - Mesh nodes must be unparented, have no children, no matrix, an identity rotation (tolerance
//   1e-6) and finite positive scale; anything else is rejected, not approximated.
// - Nodes whose name starts with "COL_" become collision boxes (StaticBox); other mesh nodes become
//   visual boxes. Nodes without a mesh and without the prefix are ignored.
// - The loader is a prototype for one authored test asset; it is not a general glTF importer.

#include "experimental/SimulationWorld.h"

#include <array>
#include <cstddef>
#include <string>
#include <vector>

namespace street_asset {

constexpr std::size_t maxFileBytes = 16u * 1024u * 1024u; // whole .glb file
constexpr std::size_t maxJsonBytes = 1024u * 1024u; // JSON chunk (document size limit)
constexpr std::size_t maxJsonDepth = 64; // nesting depth of arrays and objects
constexpr double rotationTolerance = 1e-6;

struct CollisionBox {
	std::string name;
	physics::experimental::StaticBox box;
};

struct VisualBox {
	std::string name;
	std::array<float, 3> minimum;
	std::array<float, 3> maximum;
};

struct StreetAsset {
	std::vector<CollisionBox> collisionBoxes; // node order
	std::vector<VisualBox> visualBoxes; // node order
};

// Both entry points return false with a non-empty error and leave output unchanged on failure.
// On success output is replaced and error is cleared.
bool loadStreetAsset(const unsigned char* bytes, std::size_t size, StreetAsset& output, std::string& error);
bool loadStreetAssetFile(const std::string& path, StreetAsset& output, std::string& error);

}
