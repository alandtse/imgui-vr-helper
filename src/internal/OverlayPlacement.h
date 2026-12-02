// SPDX-License-Identifier: GPL-3.0-or-later WITH LicenseRef-Modding-Exception
// Copyright (c) 2025 ImGuiVRHelper contributors. See COPYING and EXCEPTIONS.md.
//
// Pure HMD placement clamping and welcome-offset helpers (zero CommonLibVR /
// Windows dependencies so headless unit tests exercise the exact production path).

#pragma once

#include "internal/HUDGeometry.h"

#include <algorithm>
#include <cmath>

namespace ImGuiVRHelper::Overlay::Placement
{
	inline constexpr float kMinHMDOffsetX = -2.0f;
	inline constexpr float kMaxHMDOffsetX = 2.0f;
	inline constexpr float kMinHMDOffsetY = -2.0f;
	inline constexpr float kMaxHMDOffsetY = 2.0f;
	inline constexpr float kMinHMDOffsetZ = -3.0f;
	// -Z is forward in HMD space; keep >= 25 cm ahead so panels never land inside lenses or behind the head.
	inline constexpr float kMaxHMDOffsetZ = -0.25f;

	inline constexpr float kMinGlobalHUDDepthMetres = 0.3f;
	inline constexpr float kDefaultHUDDepthMetres = 1.0f;
	inline constexpr float kDefaultHUDCoverage = 0.5f;
	inline constexpr float kMinHUDCoverage = 0.2f;
	inline constexpr float kMaxHUDCoverage = 1.0f;

	/// Clamp HMD-relative offsets (meters; -Z is forward) to valid in-front bounds.
	/// Non-finite inputs fall back to the provided defaults before clamping.
	/// Returns true if any coordinate was adjusted.
	inline bool ClampHMDOffsets(float& x, float& y, float& z,
		float defaultX, float defaultY, float defaultZ) noexcept
	{
		const float origX = x;
		const float origY = y;
		const float origZ = z;

		const float safeX = std::isfinite(x) ? x : defaultX;
		const float safeY = std::isfinite(y) ? y : defaultY;
		const float safeZ = std::isfinite(z) ? z : defaultZ;

		x = std::clamp(safeX, kMinHMDOffsetX, kMaxHMDOffsetX);
		y = std::clamp(safeY, kMinHMDOffsetY, kMaxHMDOffsetY);
		z = std::clamp(safeZ, kMinHMDOffsetZ, kMaxHMDOffsetZ);

		return x != origX || y != origY || z != origZ;
	}

	/// Compute HMD-relative offsets matching the HUD/welcome plane center
	/// (X = 0, Y = frustum center at `hudDepth`, Z = -hudDepth), clamped to valid bounds.
	inline void ComputeWelcomeMenuOffsets(float hudDepth, float hudCoverage,
		bool haveProj, const float projL[4], const float projR[4],
		float& outX, float& outY, float& outZ) noexcept
	{
		const float depth = std::isfinite(hudDepth) ?
		                        std::max(kMinGlobalHUDDepthMetres, hudDepth) :
		                        kDefaultHUDDepthMetres;
		const float cover = std::isfinite(hudCoverage) ?
		                        std::clamp(hudCoverage, kMinHUDCoverage, kMaxHUDCoverage) :
		                        kDefaultHUDCoverage;

		float centerY = 0.0f;
		if (haveProj && projL && projR) {
			const auto quad = InSceneOverlay::ComputeHUDQuad(projL, projR, depth, cover);
			if (std::isfinite(quad.centerY))
				centerY = quad.centerY;
		}

		outX = 0.0f;
		outY = centerY;
		outZ = -depth;
		ClampHMDOffsets(outX, outY, outZ, 0.0f, 0.0f, -kDefaultHUDDepthMetres);
	}
}
