// SPDX-License-Identifier: GPL-3.0-or-later WITH LicenseRef-Modding-Exception
// Copyright (c) 2025 ImGuiVRHelper contributors. See COPYING and EXCEPTIONS.md.
//
// Pure HMD placement clamping and welcome-offset helpers (zero CommonLibVR /
// Windows dependencies so headless unit tests exercise the exact production path).

#pragma once

#include "internal/HMDSafeArea.h"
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

	// Built-in HMD-relative menu offsets (meters; -Z is forward). These live here
	// rather than in Overlay.h so the "has the user moved it?" rule below and its
	// tests share one definition with production.
	inline constexpr float kDefaultHMDOffsetX = 0.195f;
	inline constexpr float kDefaultHMDOffsetY = -0.375f;
	inline constexpr float kDefaultHMDOffsetZ = -1.355f;

	inline constexpr float kMinGlobalHUDDepthMetres = 0.3f;
	inline constexpr float kDefaultHUDDepthMetres = 1.0f;
	inline constexpr float kDefaultHUDCoverage = 0.5f;
	inline constexpr float kMinHUDCoverage = 0.2f;
	inline constexpr float kMaxHUDCoverage = 1.0f;

	/// Tolerance for deciding whether saved offsets still match the built-in defaults.
	/// Loose enough to absorb float round-tripping through a text TOML file, tight
	/// enough that any deliberate nudge counts as a user choice.
	inline constexpr float kDefaultOffsetToleranceMetres = 1e-4f;

	/// True when saved offsets differ from the built-in defaults, i.e. the user
	/// moved the panel themselves.
	///
	/// This deliberately compares VALUES rather than asking whether the keys exist
	/// in the settings file: SaveSettings always writes hmdOffsetX/Y/Z, so every
	/// file the helper has ever written contains them. A presence test would call
	/// every existing user "customised" and silently disable the startup
	/// relocation into the HMD's safe area -- the one case it exists for.
	inline bool OffsetsDifferFromDefaults(float x, float y, float z,
		float defaultX, float defaultY, float defaultZ) noexcept
	{
		const auto differs = [](float v, float d) {
			return !std::isfinite(v) || std::abs(v - d) > kDefaultOffsetToleranceMetres;
		};
		return differs(x, defaultX) || differs(y, defaultY) || differs(z, defaultZ);
	}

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

	/// Fit an HMD-relative 3D panel (`panelWidthMeters` x `panelHeightMeters`) into
	/// `safeTangents` by pushing depth out if needed (within HMD depth bounds) and
	/// centering or clamping X/Y inside the safe cone. Returns true if adjusted.
	inline bool ComputeSafePanelOffsets(const Util::HMDRectTangents& safeTangents,
		float panelWidthMeters, float panelHeightMeters, float desiredDepth,
		bool preserveXYWhenInside, float& inOutX, float& inOutY, float& outZ) noexcept
	{
		const float origX = inOutX;
		const float origY = inOutY;
		const float origZ = outZ;

		const float fallbackDepth = std::isfinite(desiredDepth) ?
		                                std::clamp(desiredDepth, -kMaxHMDOffsetZ, -kMinHMDOffsetZ) :
		                                kDefaultHUDDepthMetres;
		if (!safeTangents.IsValid() || panelWidthMeters <= 0.0f || panelHeightMeters <= 0.0f) {
			if (!preserveXYWhenInside) {
				inOutX = 0.0f;
				inOutY = 0.0f;
			}
			outZ = -fallbackDepth;
			ClampHMDOffsets(inOutX, inOutY, outZ, 0.0f, 0.0f, -kDefaultHUDDepthMetres);
			return inOutX != origX || inOutY != origY || outZ != origZ;
		}

		// Slight inset (2%) keeps corner border pixels off exact mask triangle edges.
		constexpr float kCornerMargin = 0.96f;
		const float availW = std::max(0.05f, safeTangents.Width() * kCornerMargin);
		const float availH = std::max(0.05f, safeTangents.Height() * kCornerMargin);
		const float neededDepthW = panelWidthMeters / availW;
		const float neededDepthH = panelHeightMeters / availH;
		const float fitDepth = std::clamp(
			std::max({ fallbackDepth, neededDepthW, neededDepthH }),
			-kMaxHMDOffsetZ, -kMinHMDOffsetZ);

		const float safeMinX = safeTangents.left * fitDepth;
		const float safeMaxX = safeTangents.right * fitDepth;
		const float safeMinY = safeTangents.bottom * fitDepth;
		const float safeMaxY = safeTangents.top * fitDepth;
		const float centerX = safeTangents.CenterX() * fitDepth;
		const float centerY = safeTangents.CenterY() * fitDepth;

		const float minCenterX = safeMinX + 0.5f * panelWidthMeters;
		const float maxCenterX = safeMaxX - 0.5f * panelWidthMeters;
		const float minCenterY = safeMinY + 0.5f * panelHeightMeters;
		const float maxCenterY = safeMaxY - 0.5f * panelHeightMeters;

		if (preserveXYWhenInside && std::isfinite(inOutX) && minCenterX <= maxCenterX) {
			inOutX = std::clamp(inOutX, minCenterX, maxCenterX);
		} else {
			inOutX = centerX;
		}

		if (preserveXYWhenInside && std::isfinite(inOutY) && minCenterY <= maxCenterY) {
			inOutY = std::clamp(inOutY, minCenterY, maxCenterY);
		} else {
			inOutY = centerY;
		}

		outZ = -fitDepth;
		ClampHMDOffsets(inOutX, inOutY, outZ, centerX, centerY, -fallbackDepth);
		return inOutX != origX || inOutY != origY || outZ != origZ;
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

	/// Safe-area-aware welcome/recenter offsets that ensure the `panelWidth` x
	/// `panelHeight` menu fits inside the binocular unmasked frustum when available.
	inline void ComputeSafeWelcomeMenuOffsets(float hudDepth, float hudCoverage,
		float panelWidthMeters, float panelHeightMeters,
		const Util::HMDSafeAreaResult& safeArea,
		bool haveProj, const float projL[4], const float projR[4],
		float& outX, float& outY, float& outZ) noexcept
	{
		if (safeArea.valid && safeArea.safeTangents.IsValid() &&
			panelWidthMeters > 0.0f && panelHeightMeters > 0.0f) {
			const float depth = std::isfinite(hudDepth) ?
			                        std::max(kMinGlobalHUDDepthMetres, hudDepth) :
			                        kDefaultHUDDepthMetres;
			ComputeSafePanelOffsets(safeArea.safeTangents, panelWidthMeters, panelHeightMeters,
				depth, false, outX, outY, outZ);
			return;
		}
		ComputeWelcomeMenuOffsets(hudDepth, hudCoverage, haveProj, projL, projR, outX, outY, outZ);
	}
}
