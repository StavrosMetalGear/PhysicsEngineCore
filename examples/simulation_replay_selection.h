#pragma once

#include "simulation_replay.h"

namespace simulation_replay {

class ReplaySelection {
public:
	void clear() { id_ = invalidBodyId; }
	BodyId id() const { return id_; }
	const SphereSnapshot* selected(const Frame* frame) const
	{
		if (frame && id_ != invalidBodyId)
			for (const auto& body : frame->bodies) if (body.id == id_) return &body;
		return nullptr;
	}
	void reconcile(const Frame* frame) { if (!selected(frame)) clear(); }
	bool next(const Frame* frame, bool backwards = false)
	{
		if (!frame || frame->bodies.empty()) { clear(); return false; }
		std::size_t index = 0;
		for (; index < frame->bodies.size(); ++index) if (frame->bodies[index].id == id_) break;
		if (index == frame->bodies.size()) index = backwards ? frame->bodies.size() - 1 : 0;
		else if (backwards) index = index == 0 ? frame->bodies.size() - 1 : index - 1;
		else index = (index + 1) % frame->bodies.size();
		id_ = frame->bodies[index].id;
		return true;
	}
private:
	BodyId id_ = invalidBodyId;
};

}
