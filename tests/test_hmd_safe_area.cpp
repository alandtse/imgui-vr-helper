// SPDX-License-Identifier: GPL-3.0-or-later WITH LicenseRef-Modding-Exception
// Copyright (c) 2025 ImGuiVRHelper contributors. See COPYING and EXCEPTIONS.md.

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <limits>

#include "internal/HMDSafeArea.h"
#include "internal/HUDGeometry.h"
#include "internal/OverlayPlacement.h"

using Catch::Approx;
using namespace ImGuiVRHelper::Util;
using namespace ImGuiVRHelper::InSceneOverlay;
using namespace ImGuiVRHelper::Overlay::Placement;

namespace
{
	void SetYawEyeToHead(HMDEyeGeometry& eye, float ipdOffsetX, float yawDeg)
	{
		const float rad = yawDeg * 0.0174532925f;
		const float c = std::cos(rad);
		const float s = std::sin(rad);
		// OpenVR eye->head rotation around Y axis:
		// local -Z points along (-sin(yaw), 0, -cos(yaw)) when yawDeg > 0 (leftward cant).
		eye.eyeToHead[0][0] = c;
		eye.eyeToHead[0][1] = 0.0f;
		eye.eyeToHead[0][2] = s;
		eye.eyeToHead[0][3] = ipdOffsetX;

		eye.eyeToHead[1][0] = 0.0f;
		eye.eyeToHead[1][1] = 1.0f;
		eye.eyeToHead[1][2] = 0.0f;
		eye.eyeToHead[1][3] = 0.0f;

		eye.eyeToHead[2][0] = -s;
		eye.eyeToHead[2][1] = 0.0f;
		eye.eyeToHead[2][2] = c;
		eye.eyeToHead[2][3] = 0.0f;
	}

	void AddCornerCutout(std::vector<Point2D>& tris, float ax, float ay, float bx, float by, float cx, float cy)
	{
		tris.push_back({ ax, ay });
		tris.push_back({ bx, by });
		tris.push_back({ cx, cy });
	}
}

TEST_CASE("PointInTriangle2D handles both CW and CCW windings and ignores degenerate tris", "[safearea]")
{
	const Point2D a{ 0.0f, 1.0f };
	const Point2D b{ 0.4f, 1.0f };
	const Point2D c{ 0.0f, 0.6f };

	REQUIRE(PointInTriangle2D(0.05f, 0.95f, a, b, c));
	REQUIRE(PointInTriangle2D(0.05f, 0.95f, a, c, b));  // reversed winding
	REQUIRE_FALSE(PointInTriangle2D(0.35f, 0.65f, a, b, c));

	const Point2D degen{ 0.2f, 1.0f };
	REQUIRE_FALSE(PointInTriangle2D(0.1f, 1.0f, a, b, degen));
}

TEST_CASE("unmasked binocular overlap narrows asymmetric raw frustums", "[safearea]")
{
	HMDEyeGeometry eyeL;
	eyeL.proj[0] = -1.2f;
	eyeL.proj[1] = 0.8f;
	eyeL.proj[2] = -1.0f;
	eyeL.proj[3] = 1.0f;

	HMDEyeGeometry eyeR;
	eyeR.proj[0] = -0.8f;
	eyeR.proj[1] = 1.2f;
	eyeR.proj[2] = -1.0f;
	eyeR.proj[3] = 1.0f;

	const auto res = ComputeSafeArea(eyeL, eyeR, 1.0f, 128);
	REQUIRE(res.valid);
	REQUIRE_FALSE(res.usedHiddenAreaMesh);
	REQUIRE(res.rawUnionTangents.left == Approx(-1.2f).margin(0.01f));
	REQUIRE(res.rawUnionTangents.right == Approx(1.2f).margin(0.01f));
	REQUIRE(res.safeTangents.left >= -0.82f);
	REQUIRE(res.safeTangents.right <= 0.82f);
	REQUIRE(res.safeTangents.Width() == Approx(1.6f).margin(0.06f));
}

TEST_CASE("corner hidden area mesh shrinks binocular safe rectangle inward cleanly", "[safearea]")
{
	HMDEyeGeometry eyeL;
	eyeL.proj[0] = -1.0f;
	eyeL.proj[1] = 1.0f;
	eyeL.proj[2] = -1.0f;
	eyeL.proj[3] = 1.0f;

	HMDEyeGeometry eyeR = eyeL;

	// Deep top-left mask cutout in Normalized NDC [0,1]^2 (v=1 is top):
	// masks u in [0, 0.4], v in [0.6, 1.0].
	AddCornerCutout(eyeL.hiddenTris, 0.0f, 1.0f, 0.45f, 1.0f, 0.0f, 0.55f);
	// Asymmetric bottom-right mask on right eye too.
	AddCornerCutout(eyeR.hiddenTris, 1.0f, 0.0f, 0.7f, 0.0f, 1.0f, 0.3f);

	const auto res = ComputeSafeArea(eyeL, eyeR, 1.0f, 128);
	REQUIRE(res.valid);
	REQUIRE(res.usedHiddenAreaMesh);
	REQUIRE(res.safeAreaFractionOfRaw < 0.9f);
	REQUIRE(res.safeAreaFractionOfRaw > 0.25f);

	// Verify all 4 corners + edge midpoints of safeTangents pass visibility check.
	const auto vis = CheckHeadPanelVisibility(
		res.safeTangents.CenterX(), res.safeTangents.CenterY(), -1.0f,
		res.safeTangents.Width(), res.safeTangents.Height(), eyeL, eyeR);
	REQUIRE(vis.valid);
	REQUIRE(vis.allCornersVisible);

	// Confirm the raw union quad WAS clipped without safe-area fitting.
	const auto rawVis = CheckHeadPanelVisibility(
		res.rawUnionTangents.CenterX(), res.rawUnionTangents.CenterY(), -1.0f,
		res.rawUnionTangents.Width(), res.rawUnionTangents.Height(), eyeL, eyeR);
	REQUIRE(rawVis.valid);
	REQUIRE_FALSE(rawVis.allCornersVisible);
	REQUIRE(rawVis.topEdgeClipped);
	REQUIRE(rawVis.leftEdgeClipped);
}

TEST_CASE("canted eye-to-head optics compute yaw angles and binocular safe overlap", "[safearea]")
{
	HMDEyeGeometry eyeL;
	eyeL.proj[0] = -1.0f;
	eyeL.proj[1] = 1.0f;
	eyeL.proj[2] = -0.9f;
	eyeL.proj[3] = 0.9f;
	SetYawEyeToHead(eyeL, -0.032f, 15.0f);  // canted 15 deg outward left

	HMDEyeGeometry eyeR = eyeL;
	SetYawEyeToHead(eyeR, 0.032f, -15.0f);  // canted 15 deg outward right

	const auto res = ComputeSafeArea(eyeL, eyeR, 1.0f, 96);
	REQUIRE(res.valid);
	REQUIRE(res.eyeCantDeg[0] == Approx(-15.0f).margin(0.1f));
	REQUIRE(res.eyeCantDeg[1] == Approx(15.0f).margin(0.1f));
	// Raw union expands well past 1.0 tangent due to outward cant.
	REQUIRE(res.rawUnionTangents.right > 1.3f);
	REQUIRE(res.rawUnionTangents.left < -1.3f);
	// Safe binocular core remains strictly narrower and visible to both eyes.
	REQUIRE(res.safeTangents.right < res.rawUnionTangents.right);
	REQUIRE(res.safeTangents.left > res.rawUnionTangents.left);

	const auto vis = CheckHeadPanelVisibility(
		res.safeTangents.CenterX(), res.safeTangents.CenterY(), -1.0f,
		res.safeTangents.Width(), res.safeTangents.Height(), eyeL, eyeR);
	REQUIRE(vis.allCornersVisible);
}

TEST_CASE("inverse hidden area mesh fallback defines visible interior", "[safearea]")
{
	HMDEyeGeometry eyeL;
	eyeL.proj[0] = -1.0f;
	eyeL.proj[1] = 1.0f;
	eyeL.proj[2] = -1.0f;
	eyeL.proj[3] = 1.0f;
	// Only an inset [0.2, 0.8] x [0.2, 0.8] square is visible in inverse mesh.
	AddCornerCutout(eyeL.inverseTris, 0.2f, 0.2f, 0.8f, 0.2f, 0.8f, 0.8f);
	AddCornerCutout(eyeL.inverseTris, 0.2f, 0.2f, 0.8f, 0.8f, 0.2f, 0.8f);

	HMDEyeGeometry eyeR = eyeL;
	const auto res = ComputeSafeArea(eyeL, eyeR, 1.0f, 100);
	REQUIRE(res.valid);
	REQUIRE(res.usedHiddenAreaMesh);
	REQUIRE(res.safeTangents.left >= -0.65f);
	REQUIRE(res.safeTangents.right <= 0.65f);
	REQUIRE(res.safeTangents.bottom >= -0.65f);
	REQUIRE(res.safeTangents.top <= 0.65f);
}

TEST_CASE("malformed frustums fail safely without NaNs", "[safearea]")
{
	HMDEyeGeometry bad;
	bad.proj[0] = 1.0f;
	bad.proj[1] = -1.0f;  // inverted left > right
	bad.proj[2] = -1.0f;
	bad.proj[3] = 1.0f;
	HMDEyeGeometry good = bad;
	good.proj[0] = -1.0f;
	good.proj[1] = 1.0f;

	const auto res = ComputeSafeArea(bad, good, 1.0f, 64);
	REQUIRE_FALSE(res.valid);

	const float proj[4] = { -1.0f, 1.0f, -1.0f, 1.0f };
	const HUDQuad fallback = ComputeEffectiveHUDQuad(true, res, proj, proj, 1.0f, 0.5f);
	REQUIRE(fallback.width == Approx(1.0f));
	REQUIRE(fallback.height == Approx(1.0f));
}

TEST_CASE("ComputeSafeHUDQuad and ComputeSafePanelOffsets place panels inside safe cone", "[safearea][placement]")
{
	HMDEyeGeometry eyeL;
	eyeL.proj[0] = -0.9f;
	eyeL.proj[1] = 0.8f;
	eyeL.proj[2] = -0.9f;
	eyeL.proj[3] = 0.9f;
	HMDEyeGeometry eyeR = eyeL;
	eyeR.proj[0] = -0.8f;
	eyeR.proj[1] = 0.9f;
	AddCornerCutout(eyeL.hiddenTris, 0.0f, 1.0f, 0.35f, 1.0f, 0.0f, 0.65f);
	AddCornerCutout(eyeR.hiddenTris, 1.0f, 1.0f, 0.65f, 1.0f, 1.0f, 0.65f);

	const auto safeArea = ComputeSafeArea(eyeL, eyeR, 1.0f, 128);
	REQUIRE(safeArea.valid);

	const float raw[4] = { -0.9f, 0.9f, -0.9f, 0.9f };
	const HUDQuad hud = ComputeEffectiveHUDQuad(true, safeArea, raw, raw, 1.0f, 1.0f);
	REQUIRE(hud.width > 0.0f);
	REQUIRE(hud.width <= safeArea.safeTangents.Width() + 1e-4f);
	REQUIRE(hud.height <= safeArea.safeTangents.Height() + 1e-4f);

	// 1.0m wide x 0.5625m tall panel requested very close (0.4m) would clip; ComputeSafePanelOffsets pushes Z out.
	float x = 0.5f, y = 0.5f, z = -0.4f;
	const bool changed = ComputeSafePanelOffsets(
		safeArea.safeTangents, 1.0f, 0.5625f, 0.4f, false, x, y, z);
	REQUIRE(changed);
	REQUIRE(z < -0.5f);

	const auto panelVis = CheckHeadPanelVisibility(x, y, z, 1.0f, 0.5625f, eyeL, eyeR);
	REQUIRE(panelVis.valid);
	REQUIRE(panelVis.allCornersVisible);
}

// The startup relocation into the safe area only runs when the user has NOT
// moved the panel. That decision used to test whether hmdOffsetX/Y/Z were
// present in the TOML, which is always true because SaveSettings writes them --
// so the relocation never ran for any existing user. These pin the value-based
// rule that replaced it.
TEST_CASE("placement: offsets equal to the defaults count as untouched")
{
	using namespace ImGuiVRHelper::Overlay;
	const float dx = Placement::kDefaultHMDOffsetX;
	const float dy = Placement::kDefaultHMDOffsetY;
	const float dz = Placement::kDefaultHMDOffsetZ;

	REQUIRE_FALSE(Placement::OffsetsDifferFromDefaults(dx, dy, dz, dx, dy, dz));

	// A text TOML round-trip must not be mistaken for a user edit.
	const float nudged = dx + 1e-6f;
	REQUIRE_FALSE(Placement::OffsetsDifferFromDefaults(nudged, dy, dz, dx, dy, dz));
}

TEST_CASE("placement: any deliberate move counts as customised")
{
	using namespace ImGuiVRHelper::Overlay;
	const float dx = Placement::kDefaultHMDOffsetX;
	const float dy = Placement::kDefaultHMDOffsetY;
	const float dz = Placement::kDefaultHMDOffsetZ;

	REQUIRE(Placement::OffsetsDifferFromDefaults(dx + 0.001f, dy, dz, dx, dy, dz));
	REQUIRE(Placement::OffsetsDifferFromDefaults(dx, dy - 0.001f, dz, dx, dy, dz));
	REQUIRE(Placement::OffsetsDifferFromDefaults(dx, dy, dz + 0.001f, dx, dy, dz));
}

TEST_CASE("placement: non-finite saved offsets are never treated as intentional")
{
	using namespace ImGuiVRHelper::Overlay;
	const float dx = Placement::kDefaultHMDOffsetX;
	const float dy = Placement::kDefaultHMDOffsetY;
	const float dz = Placement::kDefaultHMDOffsetZ;

	// A corrupt value must not pin the panel where ClampHMDOffsets would fight it.
	REQUIRE(Placement::OffsetsDifferFromDefaults(std::nanf(""), dy, dz, dx, dy, dz));
	REQUIRE(Placement::OffsetsDifferFromDefaults(dx, INFINITY, dz, dx, dy, dz));
}
