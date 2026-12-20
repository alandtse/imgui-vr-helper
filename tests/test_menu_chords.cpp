// SPDX-License-Identifier: GPL-3.0-or-later WITH LicenseRef-Modding-Exception
// Copyright (c) 2025 ImGuiVRHelper contributors. See COPYING and EXCEPTIONS.md.

#include <catch2/catch_test_macros.hpp>

#include "internal/MenuChords.h"

namespace API = ImGuiVRHelperPluginAPI;
using namespace ImGuiVRHelper::MenuChords;

TEST_CASE("defaults are the same-hand and split-hand chords", "[menuchords]")
{
	const auto def = DefaultOpenChords();
	REQUIRE(def.size() == 2);
	REQUIRE(SameChord(def[0], PresetChord(Preset::SameHand)));
	REQUIRE(SameChord(def[1], PresetChord(Preset::SplitHands)));
}

TEST_CASE("split-hands preset spans two controllers", "[menuchords]")
{
	const Chord c = PresetChord(Preset::SplitHands);
	REQUIRE(c.size() == 2);
	REQUIRE(c[0] == API::InputCombo::Secondary(kKeyAX));
	REQUIRE(c[1] == API::InputCombo::Primary(kKeyBY));
	REQUIRE_FALSE(SameChord(c, PresetChord(Preset::SameHand)));
}

TEST_CASE("chord equality ignores key order", "[menuchords]")
{
	const Chord a{ API::InputCombo::Secondary(7), API::InputCombo::Primary(1) };
	const Chord b{ API::InputCombo::Primary(1), API::InputCombo::Secondary(7) };
	REQUIRE(SameChord(a, b));
}

TEST_CASE("AddChord appends alternatives and rejects duplicates", "[menuchords]")
{
	ChordList list = DefaultOpenChords();
	REQUIRE(AddChord(list, { API::InputCombo::Primary(2) }));
	REQUIRE(list.size() == 3);
	REQUIRE_FALSE(AddChord(list, PresetChord(Preset::SplitHands)));
	REQUIRE_FALSE(AddChord(list, { API::InputCombo::Primary(1), API::InputCombo::Secondary(7) }));
	REQUIRE(list.size() == 3);
}

TEST_CASE("AddChord enforces the list cap and rejects empty chords", "[menuchords]")
{
	ChordList list;
	for (uint32_t k = 1; k <= kMaxChords; ++k)
		REQUIRE(AddChord(list, { API::InputCombo::Primary(k) }));
	REQUIRE_FALSE(AddChord(list, { API::InputCombo::Primary(100) }));
	REQUIRE(list.size() == kMaxChords);

	ChordList empty;
	REQUIRE_FALSE(AddChord(empty, {}));
	REQUIRE_FALSE(AddChord(empty, { API::InputCombo() }));  // key 0 is invalid
}

TEST_CASE("ReplaceChord keeps the slot and refuses to duplicate another", "[menuchords]")
{
	ChordList list = DefaultOpenChords();

	REQUIRE(ReplaceChord(list, 1, { API::InputCombo::Primary(2) }));
	REQUIRE(list.size() == 2);
	REQUIRE(list[1] == Chord{ API::InputCombo::Primary(2) });

	REQUIRE_FALSE(ReplaceChord(list, 1, PresetChord(Preset::SameHand)));  // dup of slot 0
	REQUIRE_FALSE(ReplaceChord(list, 5, { API::InputCombo::Primary(3) }));
	REQUIRE(ReplaceChord(list, 0, list[0]));  // re-recording the same chord is fine
}

TEST_CASE("RemoveChord can leave the menu unbound", "[menuchords]")
{
	ChordList list = DefaultOpenChords();
	REQUIRE_FALSE(RemoveChord(list, 2));
	REQUIRE(RemoveChord(list, 0));
	REQUIRE(RemoveChord(list, 0));
	REQUIRE(list.empty());
}

TEST_CASE("packed round trip, with invalid and duplicate keys dropped", "[menuchords]")
{
	const Chord split = PresetChord(Preset::SplitHands);
	std::vector<int64_t> packed;
	for (const auto& k : split)
		packed.push_back(k.Packed());
	REQUIRE(FromPacked(packed) == split);

	packed.push_back(0);               // device 0, key 0: invalid
	packed.push_back(packed.front());  // duplicate
	REQUIRE(FromPacked(packed) == split);
}

TEST_CASE("chords drop devices the combo matcher cannot read", "[menuchords]")
{
	const Chord mixed{ API::InputCombo(API::InputDeviceType::Keyboard, 65), API::InputCombo::Secondary(7) };
	REQUIRE(Sanitize(mixed) == Chord{ API::InputCombo::Secondary(7) });
	ChordList list;
	REQUIRE_FALSE(AddChord(list, { API::InputCombo(API::InputDeviceType::Mouse, 1) }));
}
