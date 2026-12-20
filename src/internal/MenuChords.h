// SPDX-License-Identifier: GPL-3.0-or-later WITH LicenseRef-Modding-Exception
// Copyright (c) 2025 ImGuiVRHelper contributors. See COPYING and EXCEPTIONS.md.
//
// Helper-owned open-menu activation: a list of alternative chords (any one
// opens the menu) plus ready-made presets. Pure logic with no runtime
// dependencies so it can be unit tested headless.

#pragma once

#include "ImGuiVRHelperInput.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace ImGuiVRHelper::MenuChords
{
	/// One chord: every key must be held at once (devices may be mixed).
	using Chord = std::vector<ImGuiVRHelperPluginAPI::InputCombo>;
	/// Alternatives: any chord in the list activates.
	using ChordList = std::vector<Chord>;

	/// Alternative chords kept per action.
	inline constexpr std::size_t kMaxChords = 4;
	/// Keys per chord, as enforced by HelperImpl::RegisterCombo.
	inline constexpr std::size_t kMaxChordKeys = 8;

	/// RE button codes (RE::BSOpenVRControllerDevice::Keys kXA / kBY).
	inline constexpr uint32_t kKeyAX = 7;
	inline constexpr uint32_t kKeyBY = 1;

	enum class Preset
	{
		/// A/X + B/Y on the secondary hand; unpressable where the runtime maps
		/// the two to opposite ends of one dpad.
		SameHand,
		/// A/X on the secondary hand + B/Y on the primary hand: two controllers,
		/// so one hand's dpad layout cannot block it.
		SplitHands,
	};

	inline Chord PresetChord(Preset preset)
	{
		namespace API = ImGuiVRHelperPluginAPI;
		switch (preset) {
		case Preset::SplitHands:
			return { API::InputCombo::Secondary(kKeyAX), API::InputCombo::Primary(kKeyBY) };
		case Preset::SameHand:
		default:
			return { API::InputCombo::Secondary(kKeyAX), API::InputCombo::Secondary(kKeyBY) };
		}
	}

	inline ChordList DefaultOpenChords()
	{
		return { PresetChord(Preset::SameHand), PresetChord(Preset::SplitHands) };
	}

	/// Same keys regardless of order.
	inline bool SameChord(const Chord& a, const Chord& b)
	{
		if (a.size() != b.size())
			return false;
		Chord x = a, y = b;
		std::sort(x.begin(), x.end());
		std::sort(y.begin(), y.end());
		return x == y;
	}

	inline bool ContainsChord(const ChordList& list, const Chord& chord)
	{
		return std::any_of(list.begin(), list.end(),
			[&](const Chord& c) { return SameChord(c, chord); });
	}

	/// The devices the combo matcher can read.
	inline bool IsControllerDevice(ImGuiVRHelperPluginAPI::InputDeviceType d)
	{
		using Dev = ImGuiVRHelperPluginAPI::InputDeviceType;
		return d == Dev::Primary || d == Dev::Secondary || d == Dev::Both;
	}

	/// Drop keys the matcher cannot read and duplicate keys, cap the length. An
	/// empty result means the chord is unusable.
	inline Chord Sanitize(const Chord& chord)
	{
		Chord out;
		for (const auto& k : chord) {
			if (out.size() >= kMaxChordKeys)
				break;
			if (!k.IsValid() || !IsControllerDevice(k.GetDevice()) ||
				std::find(out.begin(), out.end(), k) != out.end())
				continue;
			out.push_back(k);
		}
		return out;
	}

	/// Append `chord` unless it is empty, already present or the list is full.
	inline bool AddChord(ChordList& list, const Chord& chord)
	{
		const Chord clean = Sanitize(chord);
		if (clean.empty() || list.size() >= kMaxChords || ContainsChord(list, clean))
			return false;
		list.push_back(clean);
		return true;
	}

	/// Replace chord `index`. Returns false when the index is out of range, the
	/// chord is unusable, or it would duplicate another entry.
	inline bool ReplaceChord(ChordList& list, std::size_t index, const Chord& chord)
	{
		const Chord clean = Sanitize(chord);
		if (index >= list.size() || clean.empty())
			return false;
		for (std::size_t i = 0; i < list.size(); ++i) {
			if (i != index && SameChord(list[i], clean))
				return false;
		}
		list[index] = clean;
		return true;
	}

	inline bool RemoveChord(ChordList& list, std::size_t index)
	{
		if (index >= list.size())
			return false;
		list.erase(list.begin() + static_cast<std::ptrdiff_t>(index));
		return true;
	}

	/// Settings-file value (device << 16 | key) -> combo.
	inline ImGuiVRHelperPluginAPI::InputCombo UnpackCombo(int64_t value)
	{
		const auto p = static_cast<uint32_t>(value);
		return { static_cast<ImGuiVRHelperPluginAPI::InputDeviceType>(p >> 16), p & 0xFFFFu };
	}

	inline Chord FromPacked(const std::vector<int64_t>& packed)
	{
		Chord out;
		for (const int64_t v : packed)
			out.push_back(UnpackCombo(v));
		return Sanitize(out);
	}
}
