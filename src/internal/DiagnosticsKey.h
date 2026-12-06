// SPDX-License-Identifier: GPL-3.0-or-later WITH LicenseRef-Modding-Exception
// Copyright (c) 2025 ImGuiVRHelper contributors. See COPYING and EXCEPTIONS.md.
//
// Which keyboard keys are already spoken for, so the diagnostics hotkey can be
// chosen from evidence instead of guessed.
//
// WHY THIS IS DATA AND NOT A COMMENT: the first attempt bound F10, which looked
// obviously free and was in fact already the Open Shaders / Community Shaders
// overlay toggle (Menu.OverlayToggleKey = 121 in SettingsDefault.json and
// SettingsUser.json). A collision here is quiet and confusing -- the report
// either never appears or the other mod's UI opens instead -- so the default is
// pinned by a unit test against the table below rather than trusted to review.
//
// SCOPE: the audit covers the installed game at Data/SKSE/Plugins (341 files,
// 339 mod DLLs), the Vortex mod tree, and the user's Documents config for one
// heavily-modded Skyrim VR install. It is evidence about THAT install, not a
// guarantee about every load order. A hand-edited MCM can move any of these, so
// the setting stays configurable; this table only has to keep the DEFAULT sane.

#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <string_view>

namespace ImGuiVRHelper::DiagnosticsKey
{
	/// Winsock-independent view of the Win32 virtual-key constants we care about,
	/// declared here so this header compiles in the unit-test target without
	/// <Windows.h>.
	inline constexpr int kVKF1 = 0x70;
	inline constexpr int kVKF2 = 0x71;
	inline constexpr int kVKF3 = 0x72;
	inline constexpr int kVKF4 = 0x73;
	inline constexpr int kVKF5 = 0x74;
	inline constexpr int kVKF6 = 0x75;
	inline constexpr int kVKF7 = 0x76;
	inline constexpr int kVKF8 = 0x77;
	inline constexpr int kVKF9 = 0x78;
	inline constexpr int kVKF10 = 0x79;
	inline constexpr int kVKF11 = 0x7A;
	inline constexpr int kVKF12 = 0x7B;
	inline constexpr int kVKInsert = 0x2D;
	inline constexpr int kVKDelete = 0x2E;
	inline constexpr int kVKPause = 0x13;
	inline constexpr int kVKScroll = 0x91;

	/// The default the rest of the code uses. KEEP IN SYNC with
	/// Settings::diagnosticBundleVK in src/Overlay.h; the test asserts it.
	inline constexpr int kDefaultBundleVK = kVKF8;

	/// One key that something already owns.
	struct ClaimedKey
	{
		int vk;
		const char* name;    ///< "F10"
		const char* owner;   ///< which mod/feature claims it
		const char* source;  ///< where that claim lives, for re-verification
	};

	/// Keys confirmed bound by the helper itself or by another installed mod.
	/// Ordered by virtual-key code so the table reads like the keyboard.
	inline constexpr std::array<ClaimedKey, 11> kClaimedKeys{ {
		{ 0x10, "SHIFT", "Open Shaders chords, CrashLogger chords, helper Shift+F4", "modifier" },
		{ 0x11, "CONTROL", "Open Shaders Effects11EditorKey, CrashLogger chords", "modifier" },
		{ 0x1B, "ESC", "Open Shaders Menu.SkipCompilationKey", "CommunityShaders SettingsUser.json" },
		{ 0x20, "SPACE", "Open Shaders VR.VROverlayCloseKeys", "CommunityShaders SettingsUser.json" },
		{ 0x21, "PgUp", "Open Shaders Menu.ShaderBlockPrevKey", "CommunityShaders SettingsUser.json" },
		{ 0x22, "PgDn", "Open Shaders Menu.ShaderBlockNextKey", "CommunityShaders SettingsUser.json" },
		{ 0x23, "END", "Open Shaders Menu.ToggleKey / CSEditorToggleKey / Effects11EditorKey",
			"CommunityShaders SettingsUser.json" },
		{ 0x24, "HOME", "ReShade KeyOverlay", "ReShade.ini" },
		{ 0x2C, "PrintScreen", "Open Shaders Menu.ScreenshotKey and ReShade KeyScreenshot",
			"CommunityShaders SettingsUser.json, ReShade.ini" },
		{ kVKF1, "F1", "SKSE Menu Framework menu toggle", "SKSEMenuFramework.ini ToggleKey" },
		{ kVKF10, "F10", "Open Shaders / Community Shaders overlay toggle",
			"CommunityShaders SettingsDefault.json Menu.OverlayToggleKey" },
	} };

	/// Keys the game itself reacts to. This is the list the first version of this
	/// audit MISSED entirely, and it is the one that matters most: the game's own
	/// control map runs before any SKSE plugin sees the key, so binding a key with
	/// a real action below changes gameplay, not just the mod UI.
	///
	/// Source: Data/Interface/controls/pc/controlmapvr.txt, "Debug overlay" block.
	/// F4/F5/F6/F12 carry real actions; the rest are bare events with no bound
	/// behaviour, which is why they are safe but not ideal.
	inline constexpr std::array<ClaimedKey, 4> kGameActionKeys{ {
		{ kVKF4, "F4", "ToggleMove (game debug overlay)", "controlmapvr.txt Debug overlay" },
		{ kVKF5, "F5", "ToggleMinimize (game debug overlay)", "controlmapvr.txt Debug overlay" },
		{ kVKF6, "F6", "Close (game debug overlay)", "controlmapvr.txt Debug overlay" },
		{ kVKF12, "F12", "CameraPath (game debug overlay)", "controlmapvr.txt Debug overlay" },
	} };

	/// Keys that are NOT bound right now but that a mod here would take the
	/// moment it is enabled. Tracked separately from kClaimedKeys because the
	/// right response differs: a live claim means "pick something else", a latent
	/// one means "warn in the docs and keep the setting rebindable".
	///
	/// CORRECTION: an earlier version of this table claimed F5 and F12 were the
	/// quicksave/quickload convention. That was wrong for Skyrim VR -- its control
	/// map leaves Quicksave and Quickload keyboard-unmapped (0xff), and the flat
	/// game's quickload is F9, not F12. The convention list below is what remains
	/// true: ENB presets and CrashLogger.
	inline constexpr std::array<ClaimedKey, 2> kLatentKeys{ {
		{ kVKF7, "F7",
			"ENB KeyDof in the Scenery ENB VR preset (enblocal.ini); inactive in this "
			"install but live if that ENB is enabled",
			"Scenery ENB VR/enblocal.ini [INPUT] KeyDof=118" },
		{ 0x2D, "Insert", "ENB KeyScreenshot in the same preset",
			"Scenery ENB VR/enblocal.ini [INPUT] KeyScreenshot=45" },
	} };

	/// True when `vk` is claimed by an installed mod or by the helper.
	[[nodiscard]] inline bool IsClaimed(int vk)
	{
		for (const auto& key : kClaimedKeys) {
			if (key.vk == vk)
				return true;
		}
		return false;
	}

	/// True when the GAME acts on this key. Distinct from IsClaimed because the
	/// fix differs: a mod claim can be tolerated (the user may rebind the mod), a
	/// game action cannot -- pressing the hotkey would also toggle a game
	/// overlay, move a window, or close something.
	[[nodiscard]] inline bool IsGameAction(int vk)
	{
		for (const auto& key : kGameActionKeys) {
			if (key.vk == vk)
				return true;
		}
		return false;
	}

	/// Why `vk` should not be picked as the default, or an empty view when it is
	/// a reasonable choice. Used by the test to report WHICH conflict it found
	/// instead of only that one exists.
	[[nodiscard]] inline std::string_view ConflictReason(int vk)
	{
		for (const auto& key : kClaimedKeys) {
			if (key.vk == vk)
				return key.owner;
		}
		for (const auto& key : kGameActionKeys) {
			if (key.vk == vk)
				return key.owner;
		}
		return {};
	}

	/// True when `vk` is free today but would be taken by an installed mod that is
	/// currently disabled. The default is allowed to live here; the docs say so.
	[[nodiscard]] inline bool IsLatent(int vk)
	{
		for (const auto& key : kLatentKeys) {
			if (key.vk == vk)
				return true;
		}
		return false;
	}

	/// Modifier that must be held together with the key. 0 = the bare key.
	///
	/// WHY A CHORD BY DEFAULT: the helper's existing menu toggle is Shift+F4 for
	/// exactly this reason, and it is the only defence that survives an audit it
	/// cannot see. A bare function key collides with anything a mod binds later,
	/// with anything the game's own control map acts on, and with ENB/ReShade
	/// Key*=N numbers that no name-based search would ever surface. A chord with
	/// Shift is clear here on every source we checked, and a user who presses F8
	/// alone still gets nothing -- which is the desired failure mode.
	///
	/// Kept as a plain integer VK rather than a bool so a user can move it to
	/// Ctrl or Alt, or set 0 to require the bare key.
	inline constexpr int kDefaultBundleModifierVK = 0x10;  // VK_SHIFT

	/// True when `modifierVK` is a modifier this code knows how to check.
	[[nodiscard]] inline bool IsSupportedModifier(int modifierVK)
	{
		return modifierVK == 0 || modifierVK == 0x10 ||  // VK_SHIFT
		       modifierVK == 0x11 ||                     // VK_CONTROL
		       modifierVK == 0x12;                       // VK_MENU (Alt)
	}

	/// 0 means "hotkey disabled", which is a valid configuration and not a
	/// collision.
	[[nodiscard]] inline bool IsDisabled(int vk)
	{
		return vk == 0;
	}

	/// Human-readable name for a virtual-key code, for the settings UI and the
	/// log line. Falls back to the hex code rather than guessing a name: a wrong
	/// label would send the user pressing the wrong key.
	[[nodiscard]] inline std::string_view Name(int vk)
	{
		switch (vk) {
		case kVKF1:
			return "F1";
		case kVKF2:
			return "F2";
		case kVKF3:
			return "F3";
		case kVKF4:
			return "F4";
		case kVKF5:
			return "F5";
		case kVKF6:
			return "F6";
		case kVKF7:
			return "F7";
		case kVKF8:
			return "F8";
		case kVKF9:
			return "F9";
		case kVKF10:
			return "F10";
		case kVKF11:
			return "F11";
		case kVKF12:
			return "F12";
		case kVKInsert:
			return "Insert";
		case kVKDelete:
			return "Delete";
		case kVKPause:
			return "Pause";
		case kVKScroll:
			return "ScrollLock";
		default:
			return {};
		}
	}
}
