#pragma once

#include <array>
#include <cmath>
#include <glm/glm.hpp>

// Conservative AABB tests against the six clip planes (including boundary padding).
class Frustum {
public:
	explicit Frustum(const glm::mat4& matrix) {
		const auto row = [&](int i) {
			return glm::vec4(matrix[0][i], matrix[1][i], matrix[2][i], matrix[3][i]);
		};
		const glm::vec4 r0 = row(0), r1 = row(1), r2 = row(2), r3 = row(3);
		planes_ = {r3 + r0, r3 - r0, r3 + r1, r3 - r1, r3 + r2, r3 - r2};
		for (auto& plane : planes_) {
			const float length = glm::length(glm::vec3(plane));
			if (std::isfinite(length) && length > 0.0f) plane /= length;
			else plane = glm::vec4(0.0f);
		}
	}

	bool Intersects(glm::vec3 min, glm::vec3 max, float padding = 2.0f) const {
		for (const auto& plane : planes_) {
			const glm::vec3 positive(plane.x >= 0 ? max.x : min.x,
				plane.y >= 0 ? max.y : min.y, plane.z >= 0 ? max.z : min.z);
			if (glm::dot(glm::vec3(plane), positive) + plane.w < -padding) return false;
		}
		return true;
	}

private:
	std::array<glm::vec4, 6> planes_;
};
