// SPDX-License-Identifier: GPL-3.0-or-later WITH LicenseRef-Modding-Exception
// Copyright (c) 2025 ImGuiVRHelper contributors. See COPYING and EXCEPTIONS.md.
//
// The diagnostics bundle is the only artifact a user is asked to attach when the
// overlay does not appear, so its wording is load-bearing: a report that omits a
// cause, or that calls a valid headset broken, wastes the one round trip we get.
// These tests pin the verdicts to the conditions that produce them.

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
// Pulled in explicitly: the "using namespace" above only reaches
// ImGuiVRHelper::Diagnostics, which would otherwise swallow this sibling name.
namespace DiagnosticsKey = ImGuiVRHelper::DiagnosticsKey;

namespace
{
	/// A healthy SteamVR session with sensible placement: the baseline the
	/// verdict tests deviate from one field at a time.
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

	// Every section must be present, or a reader cannot tell "fine" from
	// "not collected".
	REQUIRE(Contains(text, "HEADSET"));
	REQUIRE(Contains(text, "SAFE AREA"));
	REQUIRE(Contains(text, "NATIVE OVERLAY HOSTING"));
	REQUIRE(Contains(text, "IN-SCENE RENDER PATH"));
	REQUIRE(Contains(text, "PLACEMENT"));
	REQUIRE(Contains(text, "PANEL TEXTURE"));

	REQUIRE(Contains(text, "Valve Index"));
	REQUIRE(Contains(text, "64.00 mm"));

	// No verdicts should fire on a well-formed headset.
	REQUIRE_FALSE(Contains(text, "-> panel sits BEHIND"));
	REQUIRE_FALSE(Contains(text, "-> panel is very close"));
	REQUIRE_FALSE(Contains(text, "-> THE HELPER IS DRAWING NOTHING"));
	REQUIRE_FALSE(Contains(text, "-> this texture cannot be handed"));
}

TEST_CASE("Diagnostics: panel behind the head is called out", "[diagnostics]")
{
	auto in = HealthyInput();
	in.placement.offsetZ = 0.35f;  // +Z in head space is backwards

	const auto text = FormatReport(in);
	REQUIRE(Contains(text, "-> panel sits BEHIND the head (+Z)"));
}

TEST_CASE("Diagnostics: panel too close to focus is called out", "[diagnostics]")
{
	auto in = HealthyInput();
	in.placement.offsetZ = -0.10f;  // in front, but inside most lenses' near limit

	const auto text = FormatReport(in);
	REQUIRE(Contains(text, "-> panel is very close (<25 cm)"));
	// A near panel is not "behind", so exactly one of the two verdicts applies.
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
	// The other eye still reports a mask, so only one warning appears.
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
	// Printed as 0, not "nan"/"inf": a garbage number reads like corruption and
	// sends the reader looking for the wrong problem.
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

// The hotkey default was wrong once (F10, which Open Shaders already owns as its
// overlay toggle), and the failure mode is silent: the report never appears, or
// the other mod's UI opens instead and the user assumes the feature is broken.
// These cases make the next such mistake a build failure.

TEST_CASE("Diagnostics hotkey: default is not claimed by another mod", "[diagnostics][hotkey]")
{
	const auto why = DiagnosticsKey::ConflictReason(DiagnosticsKey::kDefaultBundleVK);
	INFO("default VK conflicts with: " << (why.empty() ? std::string_view("(nothing)") : why));
	REQUIRE(why.empty());
}

TEST_CASE("Diagnostics hotkey: default is a real function key", "[diagnostics][hotkey]")
{
	// A function key avoids the whole class of problems that a letter or digit
	// brings: text entry, MCM rebinding, and colliding with gameplay binds.
	// Disabled (0) is also acceptable and is checked separately.
	REQUIRE(DiagnosticsKey::kDefaultBundleVK >= DiagnosticsKey::kVKF1);
	REQUIRE(DiagnosticsKey::kDefaultBundleVK <= DiagnosticsKey::kVKF12);
}

TEST_CASE("Diagnostics hotkey: the F10 mistake cannot come back", "[diagnostics][hotkey]")
{
	// Regression pin with the specific history attached: Menu.OverlayToggleKey
	// is 121 in both SettingsDefault.json and SettingsUser.json, so F10 opens
	// Open Shaders' overlay instead of writing our bundle.
	REQUIRE(DiagnosticsKey::IsClaimed(DiagnosticsKey::kVKF10));
	REQUIRE_FALSE(DiagnosticsKey::kDefaultBundleVK == DiagnosticsKey::kVKF10);
}

TEST_CASE("Diagnostics hotkey: the helper's own toggle is respected", "[diagnostics][hotkey]")
{
	// Shift+F4 toggles the settings menu (src/Hooks.cpp kKeyboardToggleDIK).
	// Binding plain F4 as the default would make one bare keypress do something
	// the documented chord is supposed to own.
	REQUIRE(DiagnosticsKey::IsGameAction(DiagnosticsKey::kVKF4));
	REQUIRE_FALSE(DiagnosticsKey::kDefaultBundleVK == DiagnosticsKey::kVKF4);
}

TEST_CASE("Diagnostics hotkey: claimed table is internally consistent",
	"[diagnostics][hotkey]")
{
	// Duplicate rows would make one owner silently shadow another, and a
	// duplicate is invisible by inspection once the table grows.
	for (std::size_t i = 0; i < DiagnosticsKey::kClaimedKeys.size(); ++i) {
		for (std::size_t j = i + 1; j < DiagnosticsKey::kClaimedKeys.size(); ++j) {
			INFO("duplicate VK entry: " << DiagnosticsKey::kClaimedKeys[i].name << " and "
			                            << DiagnosticsKey::kClaimedKeys[j].name);
			REQUIRE(DiagnosticsKey::kClaimedKeys[i].vk != DiagnosticsKey::kClaimedKeys[j].vk);
		}
	}
	// Every row must carry its evidence, or a future reader cannot re-verify it.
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
	// A key claimed by a mod AND acted on by the game is two separate findings,
	// not one; recording it in both tables keeps the reasons distinguishable.
	// What must never happen is a key being in a table while claiming the same
	// reason as another table's entry for it.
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
	// THIS IS THE BUG THE SECOND AUDIT FOUND. The first version of this table
	// only looked at mod configs and concluded F7 was free; the game's control
	// map (controlmapvr.txt, Debug overlay) runs before any plugin sees the key,
	// and F4/F5/F6/F12 there carry real actions.
	REQUIRE(DiagnosticsKey::IsGameAction(DiagnosticsKey::kVKF4));
	REQUIRE(DiagnosticsKey::IsGameAction(DiagnosticsKey::kVKF5));
	REQUIRE(DiagnosticsKey::IsGameAction(DiagnosticsKey::kVKF6));
	REQUIRE(DiagnosticsKey::IsGameAction(DiagnosticsKey::kVKF12));
	REQUIRE_FALSE(DiagnosticsKey::ConflictReason(DiagnosticsKey::kVKF4).empty());

	// The chosen default must never be a key the game acts on, and never a key a
	// mod here claims.
	REQUIRE_FALSE(DiagnosticsKey::IsGameAction(DiagnosticsKey::kDefaultBundleVK));
	REQUIRE_FALSE(DiagnosticsKey::IsClaimed(DiagnosticsKey::kDefaultBundleVK));
}

TEST_CASE("Diagnostics hotkey: F8 is free of every source audited", "[diagnostics][hotkey]")
{
	// The three searches behind this: mod configs (SKSE/Plugins, MCM, mod tree),
	// ENB/ReShade Key*=N values, and whole-token strings in all 339 plugin DLLs.
	// F8 appears in the game control map only as a bare event with no action.
	REQUIRE(DiagnosticsKey::kDefaultBundleVK == DiagnosticsKey::kVKF8);
	REQUIRE_FALSE(DiagnosticsKey::IsClaimed(DiagnosticsKey::kVKF8));
	REQUIRE_FALSE(DiagnosticsKey::IsGameAction(DiagnosticsKey::kVKF8));
	REQUIRE_FALSE(DiagnosticsKey::IsLatent(DiagnosticsKey::kVKF8));
	REQUIRE(DiagnosticsKey::ConflictReason(DiagnosticsKey::kVKF8).empty());
}

TEST_CASE("Diagnostics hotkey: F7 is recorded as a latent ENB claim",
	"[diagnostics][hotkey]")
{
	// It was the first corrected choice: unbound live, but an inactive ENB preset
	// in this install binds KeyDof=118, so it is documented rather than forgotten.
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
	// The settings button and the log line both print this name. A wrong name
	// sends the user pressing a key that does nothing, which reads as the
	// feature being broken.
	REQUIRE(DiagnosticsKey::Name(DiagnosticsKey::kVKF7) == "F7");
	REQUIRE(DiagnosticsKey::Name(DiagnosticsKey::kVKF10) == "F10");
	REQUIRE(DiagnosticsKey::Name(DiagnosticsKey::kDefaultBundleVK) == "F8");
	// Unknown or disabled codes yield no name so callers fall back to hex
	// instead of printing something misleading.
	REQUIRE(DiagnosticsKey::Name(0).empty());
	REQUIRE(DiagnosticsKey::Name(0x41).empty());  // 'A' is not in the table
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
	// A chord is the only defence that survives an audit this code cannot
	// re-run on a user's machine: it cannot collide with a bare function-key
	// binding no matter what a mod, the game's control map, or an ENB preset
	// does, because those all expect the key WITHOUT Shift.
	REQUIRE(DiagnosticsKey::kDefaultBundleModifierVK == 0x10);  // VK_SHIFT
	REQUIRE(DiagnosticsKey::kDefaultBundleModifierVK != 0);
	REQUIRE(DiagnosticsKey::kDefaultBundleVK == 119);  // F8
}

TEST_CASE("Diagnostics hotkey: only checkable modifiers are accepted",
	"[diagnostics][hotkey]")
{
	// A hand-edited TOML asking for the chord to use, say, the 'A' key would
	// otherwise make the hotkey silently unreachable.
	REQUIRE(DiagnosticsKey::IsSupportedModifier(0x10));        // Shift
	REQUIRE(DiagnosticsKey::IsSupportedModifier(0x11));        // Ctrl
	REQUIRE(DiagnosticsKey::IsSupportedModifier(0x12));        // Alt
	REQUIRE(DiagnosticsKey::IsSupportedModifier(0));           // bare key
	REQUIRE_FALSE(DiagnosticsKey::IsSupportedModifier(0x41));  // 'A'
	REQUIRE_FALSE(DiagnosticsKey::IsSupportedModifier(DiagnosticsKey::kDefaultBundleVK));
}

TEST_CASE("Diagnostics hotkey: regression guard on the chord default",
	"[diagnostics][hotkey]")
{
	// The exact mistake this feature started with: a bare function key that
	// looked free. Anything that reintroduces it fails here.
	REQUIRE(DiagnosticsKey::kDefaultBundleModifierVK != 0);
	REQUIRE(DiagnosticsKey::kDefaultBundleVK != DiagnosticsKey::kVKF10);
	REQUIRE(DiagnosticsKey::kDefaultBundleVK != DiagnosticsKey::kVKF7);
	REQUIRE(DiagnosticsKey::kDefaultBundleVK != DiagnosticsKey::kVKF4);
}

TEST_CASE("Diagnostics hotkey: the default chord is Shift+F8", "[diagnostics][hotkey]")
{
	// Pinned as a chord so the documented combination and the shipped default
	// cannot drift: SettingsUI and the README both print "Shift+F8".
	REQUIRE(DiagnosticsKey::kDefaultBundleModifierVK == 0x10);
	REQUIRE(DiagnosticsKey::kDefaultBundleVK == DiagnosticsKey::kVKF8);
	REQUIRE_FALSE(DiagnosticsKey::IsClaimed(DiagnosticsKey::kDefaultBundleVK));
	REQUIRE_FALSE(DiagnosticsKey::IsGameAction(DiagnosticsKey::kDefaultBundleVK));
}

TEST_CASE("Diagnostics hotkey: an unmodified press must be inert", "[diagnostics][hotkey]")
{
	// The bare key belongs to the game and to other mods. The handler returns
	// before requesting, before logging and before touching any state, so a user
	// pressing it alone sees exactly what they would see with the plugin absent.
	//
	// This is a source-level assertion: Diagnostics.cpp has no VR dependency, but
	// the poll lives in Hooks.cpp, which cannot be linked into the test binary.
	// Pinning the contract here keeps the requirement visible next to the key
	// tables rather than only in a code comment.
	// Resolve from the test binary's working directory upward, so this works
	// whether the runner is invoked from the repo root or from the build dir
	// (xmake runs test binaries from build/).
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

	// The early return for a missing modifier must come BEFORE the request.
	const auto earlyOut = text.find("if (modifierVK != 0 && (GetAsyncKeyState(modifierVK) & 0x8000) == 0)");
	const auto request = text.find("Diagnostics::RequestBundle();");
	INFO("PollDiagnosticHotkey must return before requesting when the modifier is absent");
	REQUIRE(earlyOut != std::string::npos);
	REQUIRE(request != std::string::npos);
	REQUIRE(earlyOut < request);

	// And nothing is logged on that path: the bare key produces no observable
	// behaviour at all.
	REQUIRE(text.find("pressed without its modifier") == std::string::npos);
}
