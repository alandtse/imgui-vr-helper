// SPDX-License-Identifier: GPL-3.0-or-later WITH LicenseRef-Modding-Exception
// Copyright (c) 2025 ImGuiVRHelper contributors. See COPYING and EXCEPTIONS.md.

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>

#include <set>

#include <limits>
#include <string>

#include "internal/DiagnosticsKey.h"
#include "internal/DiagnosticsReport.h"

using namespace ImGuiVRHelper::Diagnostics;
namespace DiagnosticsKey = ImGuiVRHelper::DiagnosticsKey;

namespace
{
	ReportInput HealthyInput()
	{
		ReportInput in;
		in.helperVersion = "1.13.0";
		in.hmdModel = "Valve Index";
		in.hmdDriver = "lighthouse";
		in.ipdKnown = true;
		in.ipdMillimetres = 64.0f;

		in.eyes[0].haveProjection = true;
		in.eyes[0].proj[0] = -1.3f;
		in.eyes[0].proj[1] = 1.1f;
		in.eyes[0].proj[2] = 1.2f;
		in.eyes[0].proj[3] = -1.2f;
		in.eyes[0].haveEyeToHead = true;
		in.eyes[0].offsetX = -0.032f;
		in.eyes[0].cantDegrees = -5.0f;
		in.eyes[0].maskTrianglesStandard = 20;
		in.eyes[1] = in.eyes[0];
		in.eyes[1].offsetX = 0.032f;
		in.eyes[1].cantDegrees = 5.0f;

		in.safeArea.valid = true;
		in.safeArea.usedHiddenAreaMesh = true;
		in.safeArea.safeAreaFractionOfRaw = 0.8f;
		in.safeArea.fitEnabled = true;

		in.backend.name = "SteamVR";
		in.backend.detected = true;
		in.backend.requested = false;
		in.backend.hosting = false;

		in.renderPath.d3dReady = true;

		in.placement.attachMode = "HMDOnly";
		in.placement.positioningMethod = "HMDRelative (follows head)";
		in.placement.offsetX = 0.195f;
		in.placement.offsetY = -0.375f;
		in.placement.offsetZ = -1.355f;

		in.panel.haveTexture = true;
		in.panel.width = 1920;
		in.panel.height = 1080;
		in.panel.format = "R8G8B8A8_UNORM (28)";
		in.panel.focusedClient = "Modex (id 7)";
		return in;
	}

	bool Contains(const std::string& haystack, const std::string& needle)
	{
		return haystack.find(needle) != std::string::npos;
	}
}

TEST_CASE("Diagnostics: healthy session reports no failure verdict", "[diagnostics]")
{
	const auto text = FormatReport(HealthyInput());

	REQUIRE(Contains(text, "HEADSET"));
	REQUIRE(Contains(text, "SAFE AREA"));
	REQUIRE(Contains(text, "NATIVE OVERLAY HOSTING"));
	REQUIRE(Contains(text, "IN-SCENE RENDER PATH"));
	REQUIRE(Contains(text, "PLACEMENT"));
	REQUIRE(Contains(text, "PANEL TEXTURE"));

	REQUIRE(Contains(text, "Valve Index"));
	REQUIRE(Contains(text, "64.00 mm"));

	REQUIRE_FALSE(Contains(text, "-> panel sits BEHIND"));
	REQUIRE_FALSE(Contains(text, "-> panel is very close"));
	REQUIRE_FALSE(Contains(text, "-> THE HELPER IS DRAWING NOTHING"));
	REQUIRE_FALSE(Contains(text, "-> this texture cannot be handed"));
}

TEST_CASE("Diagnostics: panel behind the head is called out", "[diagnostics]")
{
	auto in = HealthyInput();
	in.placement.offsetZ = 0.35f;

	const auto text = FormatReport(in);
	REQUIRE(Contains(text, "-> panel sits BEHIND the head (+Z)"));
}

TEST_CASE("Diagnostics: panel too close to focus is called out", "[diagnostics]")
{
	auto in = HealthyInput();
	in.placement.offsetZ = -0.10f;

	const auto text = FormatReport(in);
	REQUIRE(Contains(text, "-> panel is very close (<25 cm)"));
	REQUIRE_FALSE(Contains(text, "-> panel sits BEHIND"));
}

TEST_CASE("Diagnostics: a latched render path dominates the report", "[diagnostics]")
{
	auto in = HealthyInput();
	in.renderPath.disabled = true;
	in.renderPath.reason = "renderdoc.dll detected; Submit detour skipped";

	const auto text = FormatReport(in);
	REQUIRE(Contains(text, "Render path latched off: YES"));
	REQUIRE(Contains(text, "renderdoc.dll detected"));
	REQUIRE(Contains(text, "-> THE HELPER IS DRAWING NOTHING THIS SESSION"));
}

TEST_CASE("Diagnostics: hosting without a visible layer is explained", "[diagnostics]")
{
	auto in = HealthyInput();
	in.backend.requested = true;
	in.backend.hosting = true;

	const auto text = FormatReport(in);
	REQUIRE(Contains(text, "-> menus are a NATIVE compositor layer"));
}

TEST_CASE("Diagnostics: fallback to in-scene is not reported as a failure",
	"[diagnostics]")
{
	auto in = HealthyInput();
	in.backend.requested = true;
	in.backend.hosting = false;
	in.backend.name = "OpenComposite";

	const auto text = FormatReport(in);
	REQUIRE(Contains(text, "-> menus are drawn IN-SCENE (the fallback, not a failure)"));
}

TEST_CASE("Diagnostics: MSAA and copy-incompatible panels are explained",
	"[diagnostics]")
{
	auto in = HealthyInput();
	in.panel.sampleCount = 4;
	in.panel.copyCompatible = false;
	in.panel.copyReason = "panel is multisampled; a resolve is required";

	const auto text = FormatReport(in);
	REQUIRE(Contains(text, "Copy-compatible as overlay layer: NO"));
	REQUIRE(Contains(text, "panel is multisampled"));
	REQUIRE(Contains(text, "-> multisampled panel requires a resolve"));
	REQUIRE(Contains(text, "-> this texture cannot be handed to the compositor"));
}

TEST_CASE("Diagnostics: missing lens mask notes the raw-frustum fallback",
	"[diagnostics]")
{
	auto in = HealthyInput();
	in.eyes[0].maskTrianglesStandard = 0;
	in.eyes[0].maskTrianglesInverse = 0;

	const auto text = FormatReport(in);
	REQUIRE(Contains(text, "no lens mask reported"));
	REQUIRE(text.find("no lens mask reported") == text.rfind("no lens mask reported"));
}

TEST_CASE("Diagnostics: unknown IPD is never printed as a measurement",
	"[diagnostics]")
{
	auto in = HealthyInput();
	in.ipdKnown = false;

	const auto text = FormatReport(in);
	REQUIRE(Contains(text, "IPD:    unavailable"));
	REQUIRE_FALSE(Contains(text, "64.00 mm"));
}

TEST_CASE("Diagnostics: non-finite values do not corrupt the report",
	"[diagnostics]")
{
	auto in = HealthyInput();
	in.placement.offsetX = std::numeric_limits<float>::quiet_NaN();
	in.placement.offsetZ = std::numeric_limits<float>::quiet_NaN();
	in.eyes[0].proj[0] = std::numeric_limits<float>::infinity();

	const auto text = FormatReport(in);
	REQUIRE_FALSE(Contains(text, "nan"));
	REQUIRE_FALSE(Contains(text, "inf"));
	REQUIRE(Contains(text, "End of report."));
}

TEST_CASE("Diagnostics: extra lines are appended verbatim", "[diagnostics]")
{
	auto in = HealthyInput();
	in.extraLines.push_back("client 7 'Modex' v0.9 texture=yes focus=yes HUD=no");

	const auto text = FormatReport(in);
	REQUIRE(Contains(text, "ADDITIONAL STATE"));
	REQUIRE(Contains(text, "client 7 'Modex' v0.9 texture=yes focus=yes HUD=no"));
}

TEST_CASE("Diagnostics: bundle file name carries the stamp", "[diagnostics]")
{
	REQUIRE(BundleFileName("2026-12-05") == "ImGuiVRHelper-diagnostics-2026-12-05.txt");
	REQUIRE(BundleFileName("") == "ImGuiVRHelper-diagnostics-unknown-time.txt");
}

TEST_CASE("Diagnostics hotkey: default is not claimed by another mod", "[diagnostics][hotkey]")
{
	const auto why = DiagnosticsKey::ConflictReason(DiagnosticsKey::kDefaultBundleVK);
	INFO("default VK conflicts with: " << (why.empty() ? std::string_view("(nothing)") : why));
	REQUIRE(why.empty());
}

TEST_CASE("Diagnostics hotkey: default is a real function key", "[diagnostics][hotkey]")
{
	REQUIRE(DiagnosticsKey::kDefaultBundleVK >= DiagnosticsKey::kVKF1);
	REQUIRE(DiagnosticsKey::kDefaultBundleVK <= DiagnosticsKey::kVKF12);
}

TEST_CASE("Diagnostics hotkey: the F10 mistake cannot come back", "[diagnostics][hotkey]")
{
	REQUIRE(DiagnosticsKey::IsClaimed(DiagnosticsKey::kVKF10));
	REQUIRE_FALSE(DiagnosticsKey::kDefaultBundleVK == DiagnosticsKey::kVKF10);
}

TEST_CASE("Diagnostics hotkey: the helper's own toggle is respected", "[diagnostics][hotkey]")
{
	REQUIRE(DiagnosticsKey::IsGameAction(DiagnosticsKey::kVKF4));
	REQUIRE_FALSE(DiagnosticsKey::kDefaultBundleVK == DiagnosticsKey::kVKF4);
}

TEST_CASE("Diagnostics hotkey: claimed table is internally consistent",
	"[diagnostics][hotkey]")
{
	for (std::size_t i = 0; i < DiagnosticsKey::kClaimedKeys.size(); ++i) {
		for (std::size_t j = i + 1; j < DiagnosticsKey::kClaimedKeys.size(); ++j) {
			INFO("duplicate VK entry: " << DiagnosticsKey::kClaimedKeys[i].name << " and "
			                            << DiagnosticsKey::kClaimedKeys[j].name);
			REQUIRE(DiagnosticsKey::kClaimedKeys[i].vk != DiagnosticsKey::kClaimedKeys[j].vk);
		}
	}
	for (const auto& key : DiagnosticsKey::kClaimedKeys) {
		INFO("row without source: " << key.name);
		REQUIRE(key.name != nullptr);
		REQUIRE(key.owner != nullptr);
		REQUIRE(key.source != nullptr);
		REQUIRE(std::string_view(key.owner).size() > 0);
		REQUIRE(std::string_view(key.source).size() > 0);
	}
}

TEST_CASE("Diagnostics hotkey: the three tables answer different questions",
	"[diagnostics][hotkey]")
{
	std::set<int> seen;
	for (const auto& key : DiagnosticsKey::kClaimedKeys) {
		INFO("duplicate VK across mod claims: " << key.name);
		REQUIRE(seen.insert(key.vk).second);
	}
	seen.clear();
	for (const auto& key : DiagnosticsKey::kGameActionKeys) {
		INFO("duplicate VK across game actions: " << key.name);
		REQUIRE(seen.insert(key.vk).second);
	}
	seen.clear();
	for (const auto& key : DiagnosticsKey::kLatentKeys) {
		INFO("duplicate VK across latent claims: " << key.name);
		REQUIRE(seen.insert(key.vk).second);
	}
}

TEST_CASE("Diagnostics hotkey: the game's own control map is respected",
	"[diagnostics][hotkey]")
{
	REQUIRE(DiagnosticsKey::IsGameAction(DiagnosticsKey::kVKF4));
	REQUIRE(DiagnosticsKey::IsGameAction(DiagnosticsKey::kVKF5));
	REQUIRE(DiagnosticsKey::IsGameAction(DiagnosticsKey::kVKF6));
	REQUIRE(DiagnosticsKey::IsGameAction(DiagnosticsKey::kVKF12));
	REQUIRE_FALSE(DiagnosticsKey::ConflictReason(DiagnosticsKey::kVKF4).empty());

	REQUIRE_FALSE(DiagnosticsKey::IsGameAction(DiagnosticsKey::kDefaultBundleVK));
	REQUIRE_FALSE(DiagnosticsKey::IsClaimed(DiagnosticsKey::kDefaultBundleVK));
}

TEST_CASE("Diagnostics hotkey: F8 is free of every source audited", "[diagnostics][hotkey]")
{
	REQUIRE(DiagnosticsKey::kDefaultBundleVK == DiagnosticsKey::kVKF8);
	REQUIRE_FALSE(DiagnosticsKey::IsClaimed(DiagnosticsKey::kVKF8));
	REQUIRE_FALSE(DiagnosticsKey::IsGameAction(DiagnosticsKey::kVKF8));
	REQUIRE_FALSE(DiagnosticsKey::IsLatent(DiagnosticsKey::kVKF8));
	REQUIRE(DiagnosticsKey::ConflictReason(DiagnosticsKey::kVKF8).empty());
}

TEST_CASE("Diagnostics hotkey: F7 is recorded as a latent ENB claim",
	"[diagnostics][hotkey]")
{
	REQUIRE(DiagnosticsKey::IsLatent(DiagnosticsKey::kVKF7));
	REQUIRE_FALSE(DiagnosticsKey::IsClaimed(DiagnosticsKey::kVKF7));
}

TEST_CASE("Diagnostics hotkey: zero means disabled, not colliding", "[diagnostics][hotkey]")
{
	REQUIRE(DiagnosticsKey::IsDisabled(0));
	REQUIRE(DiagnosticsKey::ConflictReason(0).empty());
	REQUIRE_FALSE(DiagnosticsKey::IsDisabled(DiagnosticsKey::kDefaultBundleVK));
}

TEST_CASE("Diagnostics hotkey: names match the keys they describe", "[diagnostics][hotkey]")
{
	REQUIRE(DiagnosticsKey::Name(DiagnosticsKey::kVKF7) == "F7");
	REQUIRE(DiagnosticsKey::Name(DiagnosticsKey::kVKF10) == "F10");
	REQUIRE(DiagnosticsKey::Name(DiagnosticsKey::kDefaultBundleVK) == "F8");
	REQUIRE(DiagnosticsKey::Name(0).empty());
	REQUIRE(DiagnosticsKey::Name(0x41).empty());
}

TEST_CASE("Diagnostics hotkey: every claimed key has a printable name", "[diagnostics][hotkey]")
{
	for (const auto& key : DiagnosticsKey::kClaimedKeys) {
		INFO("claimed key without a renderable name: VK " << key.vk);
		REQUIRE_FALSE(std::string_view(key.name).empty());
	}
	for (const auto& key : DiagnosticsKey::kGameActionKeys) {
		INFO("game-action key without a renderable name: VK " << key.vk);
		REQUIRE_FALSE(std::string_view(key.name).empty());
	}
}

TEST_CASE("Diagnostics hotkey: default is a Shift chord, not a bare key",
	"[diagnostics][hotkey]")
{
	REQUIRE(DiagnosticsKey::kDefaultBundleModifierVK == 0x10);
	REQUIRE(DiagnosticsKey::kDefaultBundleModifierVK != 0);
	REQUIRE(DiagnosticsKey::kDefaultBundleVK == 119);
}

TEST_CASE("Diagnostics hotkey: only checkable modifiers are accepted",
	"[diagnostics][hotkey]")
{
	REQUIRE(DiagnosticsKey::IsSupportedModifier(0x10));
	REQUIRE(DiagnosticsKey::IsSupportedModifier(0x11));
	REQUIRE(DiagnosticsKey::IsSupportedModifier(0x12));
	REQUIRE(DiagnosticsKey::IsSupportedModifier(0));
	REQUIRE_FALSE(DiagnosticsKey::IsSupportedModifier(0x41));
	REQUIRE_FALSE(DiagnosticsKey::IsSupportedModifier(DiagnosticsKey::kDefaultBundleVK));
}

TEST_CASE("Diagnostics hotkey: regression guard on the chord default",
	"[diagnostics][hotkey]")
{
	REQUIRE(DiagnosticsKey::kDefaultBundleModifierVK != 0);
	REQUIRE(DiagnosticsKey::kDefaultBundleVK != DiagnosticsKey::kVKF10);
	REQUIRE(DiagnosticsKey::kDefaultBundleVK != DiagnosticsKey::kVKF7);
	REQUIRE(DiagnosticsKey::kDefaultBundleVK != DiagnosticsKey::kVKF4);
}

TEST_CASE("Diagnostics hotkey: the default chord is Shift+F8", "[diagnostics][hotkey]")
{
	REQUIRE(DiagnosticsKey::kDefaultBundleModifierVK == 0x10);
	REQUIRE(DiagnosticsKey::kDefaultBundleVK == DiagnosticsKey::kVKF8);
	REQUIRE_FALSE(DiagnosticsKey::IsClaimed(DiagnosticsKey::kDefaultBundleVK));
	REQUIRE_FALSE(DiagnosticsKey::IsGameAction(DiagnosticsKey::kDefaultBundleVK));
}

TEST_CASE("Diagnostics hotkey: an unmodified press must be inert", "[diagnostics][hotkey]")
{
	std::string text;
	{
		auto dir = std::filesystem::current_path();
		for (int up = 0; up < 6; ++up) {
			const auto candidate = dir / "src" / "Hooks.cpp";
			if (std::filesystem::exists(candidate)) {
				std::ifstream file(candidate, std::ios::binary);
				if (file) {
					text.assign(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>());
					break;
				}
			}
			if (!dir.has_parent_path() || dir.parent_path() == dir)
				break;
			dir = dir.parent_path();
		}
	}
	INFO("could not locate src/Hooks.cpp from the test working directory");
	REQUIRE_FALSE(text.empty());

	const auto earlyOut = text.find("if (modifierVK != 0 && (GetAsyncKeyState(modifierVK) & 0x8000) == 0)");
	const auto request = text.find("Diagnostics::RequestBundle();");
	INFO("PollDiagnosticHotkey must return before requesting when the modifier is absent");
	REQUIRE(earlyOut != std::string::npos);
	REQUIRE(request != std::string::npos);
	REQUIRE(earlyOut < request);

	REQUIRE(text.find("pressed without its modifier") == std::string::npos);
}
