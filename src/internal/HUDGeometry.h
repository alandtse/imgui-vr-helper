// SPDX-License-Identifier: GPL-3.0-or-later WITH LicenseRef-Modding-Exception
// Copyright (c) 2025 ImGuiVRHelper contributors. See COPYING and EXCEPTIONS.md.
//
// Pure geometry for the head-locked HUD panel. No runtime dependency —
// unit-testable headless.

#pragma once

#include "internal/HMDSafeArea.h"

#include <algorithm>
#include <cmath>

namespace ImGuiVRHelper::InSceneOverlay
{
	/// Size + head-space centre of the HUD panel (metres).
	struct HUDQuad
	{
		float width = 0.0f;
		float height = 0.0f;
		float centerY = 0.0f;
		float centerX = 0.0f;
	};

	/// Which end of [0,1] the near plane sits at in the scene depth buffer.
	enum class DepthConvention
	{
		Standard,  ///< near = 0, far = 1
		Reversed,  ///< near = 1, far = 0
	};

	/// Resolve a perspective depth convention; reject invalid or ambiguous ranges.
	inline bool ResolveDepthConvention(const float* m, float camNear, float camFar,
		DepthConvention& out)
	{
		if (!m || !std::isfinite(camNear) || !std::isfinite(camFar))
			return false;
		if (!(camNear > 0.0f) || !(camFar > camNear))
			return false;
		for (int i = 0; i < 16; ++i) {
			if (!std::isfinite(m[i]))
				return false;
		}
		constexpr double kRangeTolerance = 0.10;
		constexpr double kPerspectiveTolerance = 1e-4;
		if (std::abs(m[15]) > kPerspectiveTolerance || m[0] == 0.0f || m[5] == 0.0f)
			return false;
		const double span = static_cast<double>(camFar) - camNear;
		const double translation = static_cast<double>(camNear) * camFar / span;
		const auto matches = [](double actual, double expected, double tolerance) {
			return std::abs(std::abs(actual) - expected) <= tolerance * expected;
		};
		const bool rowPerspective = matches(m[11], 1.0, kPerspectiveTolerance) &&
		                            matches(m[14], translation, kRangeTolerance);
		const bool columnPerspective = matches(m[14], 1.0, kPerspectiveTolerance) &&
		                               matches(m[11], translation, kRangeTolerance);
		if (!rowPerspective && !columnPerspective)
			return false;
		const double scale = std::abs(m[10]);
		const bool reversed = matches(scale, camNear / span, kRangeTolerance);
		const bool standard = matches(scale, camFar / span, kRangeTolerance);
		if (reversed == standard)
			return false;
		out = reversed ? DepthConvention::Reversed : DepthConvention::Standard;
		return true;
	}

	/// Per-client HUD plane override, in meters and as a fraction of the view.
	/// A zero field means "use the helper's global setting".
	struct HUDPlaneOverride
	{
		float depth = 0.0f;
		float coverage = 0.0f;
	};

	inline constexpr float kMinHUDPlaneDepth = 0.01f;
	inline constexpr float kMaxHUDPlaneDepth = 5.0f;
	inline constexpr float kMinHUDPlaneCoverage = 0.2f;
	inline constexpr float kMaxHUDPlaneCoverage = 1.6f;

	/// Clamps a client-supplied plane override; non-finite or non-positive values
	/// reset that field to "use the global setting".
	inline HUDPlaneOverride SanitizeHUDPlaneOverride(float depth, float coverage)
	{
		const auto sanitize = [](float v, float lo, float hi) {
			return (std::isfinite(v) && v > 0.0f) ? std::clamp(v, lo, hi) : 0.0f;
		};
		return { sanitize(depth, kMinHUDPlaneDepth, kMaxHUDPlaneDepth),
			sanitize(coverage, kMinHUDPlaneCoverage, kMaxHUDPlaneCoverage) };
	}

	inline HUDPlaneOverride ResolveHUDPlane(HUDPlaneOverride plane, HUDPlaneOverride global)
	{
		return { plane.depth > 0.0f ? plane.depth : global.depth,
			plane.coverage > 0.0f ? plane.coverage : global.coverage };
	}

	/// Build an EYE-INDEPENDENT HUD panel so it stereo-converges: a single
	/// head-centred (X=0) quad at `hudDepth`, sized to the larger of the two
	/// eyes' half-FOVs so it still fills the view, with the disparity supplied
	/// per-eye by projection. Sizing/centring per eye instead would cancel the
	/// IPD parallax and pin the panel to infinity.
	///
	/// `projLeft` / `projRight` are each {left, right, bottom, top} raw
	/// projection tangents (left/bottom negative, right/top positive), as
	/// returned by IVRSystem::GetProjectionRaw. `coverage` trims a comfort
	/// margin off the edges.
	inline HUDQuad ComputeHUDQuad(const float projLeft[4], const float projRight[4],
		float hudDepth, float coverage)
	{
		const float lL = projLeft[0], rL = projLeft[1], bL = projLeft[2], tL = projLeft[3];
		const float lR = projRight[0], rR = projRight[1], bR = projRight[2], tR = projRight[3];

		// Half-extent tangents = max magnitude across both eyes (covers both).
		const float tanHalfX = std::max({ -lL, rL, -lR, rR });
		const float tanBottom = std::max(-bL, -bR);
		const float tanTop = std::max(tL, tR);

		HUDQuad quad;
		quad.width = (2.0f * tanHalfX * hudDepth) * coverage;
		quad.height = ((tanTop + tanBottom) * hudDepth) * coverage;
		// Horizontal centre is 0 by construction (both eyes share the panel);
		// vertical frustum centre is usually ~0.
		quad.centerY = 0.5f * (tanTop - tanBottom) * hudDepth;
		return quad;
	}

	/// Size and place a HUD panel inside a precomputed head-space rectangle (e.g.
	/// binocular unmasked safe tangents from `ComputeSafeArea`).
	inline HUDQuad ComputeSafeHUDQuad(const Util::HMDRectTangents& safeTangents,
		float hudDepth, float coverage)
	{
		HUDQuad quad;
		if (!safeTangents.IsValid() || !std::isfinite(hudDepth) || !std::isfinite(coverage))
			return quad;
		quad.width = safeTangents.Width() * hudDepth * coverage;
		quad.height = safeTangents.Height() * hudDepth * coverage;
		quad.centerX = safeTangents.CenterX() * hudDepth;
		quad.centerY = safeTangents.CenterY() * hudDepth;
		return quad;
	}

	/// Resolve the HUD quad from `safeArea` when enabled and valid, falling back
	/// to the raw projection extents otherwise.
	inline HUDQuad ComputeEffectiveHUDQuad(bool fitSafeArea, const Util::HMDSafeAreaResult& safeArea,
		const float projLeft[4], const float projRight[4], float hudDepth, float coverage)
	{
		if (fitSafeArea && safeArea.valid && safeArea.safeTangents.IsValid())
			return ComputeSafeHUDQuad(safeArea.safeTangents, hudDepth, coverage);
		return ComputeHUDQuad(projLeft, projRight, hudDepth, coverage);
	}
}
