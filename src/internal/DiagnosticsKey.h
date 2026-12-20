// SPDX-License-Identifier: GPL-3.0-or-later WITH LicenseRef-Modding-Exception
// Copyright (c) 2025 ImGuiVRHelper contributors. See COPYING and EXCEPTIONS.md.

#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <string_view>

namespace ImGuiVRHelper::DiagnosticsKey
{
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

	inline constexpr int kDefaultBundleVK = kVKF8;

	struct ClaimedKey
	{
		int vk;
		const char* name;
		const char* owner;
		const char* source;
	};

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

	inline constexpr std::array<ClaimedKey, 4> kGameActionKeys{ {
		{ kVKF4, "F4", "ToggleMove (game debug overlay)", "controlmapvr.txt Debug overlay" },
		{ kVKF5, "F5", "ToggleMinimize (game debug overlay)", "controlmapvr.txt Debug overlay" },
		{ kVKF6, "F6", "Close (game debug overlay)", "controlmapvr.txt Debug overlay" },
		{ kVKF12, "F12", "CameraPath (game debug overlay)", "controlmapvr.txt Debug overlay" },
	} };

	inline constexpr std::array<ClaimedKey, 2> kLatentKeys{ {
		{ kVKF7, "F7",
			"ENB KeyDof in the Scenery ENB VR preset (enblocal.ini); inactive in this "
			"install but live if that ENB is enabled",
			"Scenery ENB VR/enblocal.ini [INPUT] KeyDof=118" },
		{ 0x2D, "Insert", "ENB KeyScreenshot in the same preset",
			"Scenery ENB VR/enblocal.ini [INPUT] KeyScreenshot=45" },
	} };

	[[nodiscard]] inline bool IsClaimed(int vk)
	{
		for (const auto& key : kClaimedKeys) {
			if (key.vk == vk)
				return true;
		}
		return false;
	}

	[[nodiscard]] inline bool IsGameAction(int vk)
	{
		for (const auto& key : kGameActionKeys) {
			if (key.vk == vk)
				return true;
		}
		return false;
	}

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

	[[nodiscard]] inline bool IsLatent(int vk)
	{
		for (const auto& key : kLatentKeys) {
			if (key.vk == vk)
				return true;
		}
		return false;
	}

	inline constexpr int kDefaultBundleModifierVK = 0x10;  // VK_SHIFT

	[[nodiscard]] inline bool IsSupportedModifier(int modifierVK)
	{
		return modifierVK == 0 || modifierVK == 0x10 ||  // VK_SHIFT
		       modifierVK == 0x11 ||                     // VK_CONTROL
		       modifierVK == 0x12;                       // VK_MENU (Alt)
	}

	[[nodiscard]] inline bool IsDisabled(int vk)
	{
		return vk == 0;
	}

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
