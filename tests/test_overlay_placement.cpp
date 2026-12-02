// SPDX-License-Identifier: GPL-3.0-or-later WITH LicenseRef-Modding-Exception
// Copyright (c) 2025 ImGuiVRHelper contributors. See COPYING and EXCEPTIONS.md.

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <limits>

#include "internal/OverlayPlacement.h"

using Catch::Approx;
using namespace ImGuiVRHelper::Overlay::Placement;

namespace
{
	constexpr float kDefX = 0.195f;
	constexpr float kDefY = -0.375f;
	constexpr float kDefZ = -1.355f;
}

TEST_CASE("in-front HMD offsets remain unchanged", "[placement]")
{
	float x = 0.195f;
	float y = -0.375f;
	float z = -1.355f;

	REQUIRE_FALSE(ClampHMDOffsets(x, y, z, kDefX, kDefY, kDefZ));
	REQUIRE(x == Approx(0.195f));
	REQUIRE(y == Approx(-0.375f));
	REQUIRE(z == Approx(-1.355f));
}

TEST_CASE("behind-head and too-close Z offsets clamp in front of HMD", "[placement]")
{
	float x = 0.0941811f;
	float y = -1.15823f;
	float z = 0.13473f;  // behind the HMD

	REQUIRE(ClampHMDOffsets(x, y, z, kDefX, kDefY, kDefZ));
	REQUIRE(x == Approx(0.0941811f));
	REQUIRE(y == Approx(-1.15823f));
	REQUIRE(z == Approx(kMaxHMDOffsetZ));

	z = 0.0f;
	REQUIRE(ClampHMDOffsets(x, y, z, kDefX, kDefY, kDefZ));
	REQUIRE(z == Approx(kMaxHMDOffsetZ));

	z = -0.10f;
	REQUIRE(ClampHMDOffsets(x, y, z, kDefX, kDefY, kDefZ));
	REQUIRE(z == Approx(kMaxHMDOffsetZ));
}

TEST_CASE("extreme X, Y, and far Z clamp to UI bounds", "[placement]")
{
	float x = 5.0f;
	float y = -4.0f;
	float z = -9.0f;

	REQUIRE(ClampHMDOffsets(x, y, z, kDefX, kDefY, kDefZ));
	REQUIRE(x == Approx(kMaxHMDOffsetX));
	REQUIRE(y == Approx(kMinHMDOffsetY));
	REQUIRE(z == Approx(kMinHMDOffsetZ));
}

TEST_CASE("non-finite offsets fall back to defaults", "[placement]")
{
	const float nan = std::numeric_limits<float>::quiet_NaN();
	const float inf = std::numeric_limits<float>::infinity();
	float x = nan;
	float y = inf;
	float z = -inf;

	REQUIRE(ClampHMDOffsets(x, y, z, kDefX, kDefY, kDefZ));
	REQUIRE(x == Approx(kDefX));
	REQUIRE(y == Approx(kDefY));
	REQUIRE(z == Approx(kDefZ));
}

TEST_CASE("welcome menu offsets match HUD center at configured depth", "[placement]")
{
	const float symEye[4] = { -1.0f, 1.0f, -1.0f, 1.0f };
	float x = 99.0f;
	float y = 99.0f;
	float z = 99.0f;

	ComputeWelcomeMenuOffsets(1.0f, 0.5f, true, symEye, symEye, x, y, z);
	REQUIRE(x == Approx(0.0f));
	REQUIRE(y == Approx(0.0f));
	REQUIRE(z == Approx(-1.0f));

	// Asymmetric vertical frustum (top=1.5, bottom=-0.5 -> centerY = 0.5 * 1.0 * 1.0 = 0.5)
	const float asymEye[4] = { -1.0f, 1.0f, -0.5f, 1.5f };
	ComputeWelcomeMenuOffsets(1.0f, 0.5f, true, asymEye, asymEye, x, y, z);
	REQUIRE(x == Approx(0.0f));
	REQUIRE(y == Approx(0.5f));
	REQUIRE(z == Approx(-1.0f));

	// Missing projection falls back to centered Y=0 and clamps depth into [-3, -0.25]
	ComputeWelcomeMenuOffsets(5.0f, 0.5f, false, nullptr, nullptr, x, y, z);
	REQUIRE(x == Approx(0.0f));
	REQUIRE(y == Approx(0.0f));
	REQUIRE(z == Approx(kMinHMDOffsetZ));

	ComputeWelcomeMenuOffsets(0.1f, 0.5f, false, nullptr, nullptr, x, y, z);
	REQUIRE(z == Approx(-0.3f));
}
