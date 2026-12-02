// SPDX-License-Identifier: GPL-3.0-or-later WITH LicenseRef-Modding-Exception
#include <catch2/catch_test_macros.hpp>

#include <limits>

#include "internal/ButtonSources.h"

using ImGuiVRHelper::ButtonSources::Source;
using ImGuiVRHelper::ButtonSources::State;

namespace
{
	constexpr uint32_t kTriggerKey = 33;
	constexpr uint32_t kGripKey = 2;
}

TEST_CASE("button sources retain a hold until every source releases")
{
	State state;
	REQUIRE(state.Set(Source::Physical, kTriggerKey, true));
	REQUIRE(state.Set(Source::Poke, kTriggerKey, true));
	REQUIRE(state.Set(Source::Injected, kTriggerKey, true));
	REQUIRE(state.IsDown(kTriggerKey));

	REQUIRE(state.Set(Source::Poke, kTriggerKey, false));
	CHECK(state.IsDown(kTriggerKey));
	REQUIRE(state.Set(Source::Injected, kTriggerKey, false));
	CHECK(state.IsDown(kTriggerKey));
	REQUIRE(state.Set(Source::Physical, kTriggerKey, false));
	CHECK_FALSE(state.IsDown(kTriggerKey));
}

TEST_CASE("button sources keep independent injected and physical state")
{
	State state;
	REQUIRE(state.Set(Source::Physical, kTriggerKey, true));
	REQUIRE(state.Set(Source::Injected, kTriggerKey, true));
	REQUIRE(state.Set(Source::Physical, kTriggerKey, false));
	CHECK(state.IsDown(kTriggerKey));
	REQUIRE(state.Set(Source::Injected, kTriggerKey, false));
	CHECK_FALSE(state.IsDown(kTriggerKey));
}

TEST_CASE("button sources support repeated poke contact cycles")
{
	State state;
	for (int cycle = 0; cycle < 4; ++cycle) {
		REQUIRE(state.Set(Source::Poke, kTriggerKey, true));
		CHECK(state.IsDown(kTriggerKey));
		REQUIRE(state.Set(Source::Poke, kTriggerKey, false));
		CHECK_FALSE(state.IsDown(kTriggerKey));
	}
}

TEST_CASE("button sources keep keys independent and clear all sources")
{
	State state;
	REQUIRE(state.Set(Source::Physical, kTriggerKey, true));
	REQUIRE(state.Set(Source::Poke, kGripKey, true));
	CHECK(state.IsDown(kTriggerKey));
	CHECK(state.IsDown(kGripKey));

	REQUIRE(state.Set(Source::Poke, kGripKey, false));
	CHECK(state.IsDown(kTriggerKey));
	CHECK_FALSE(state.IsDown(kGripKey));

	state.Clear();
	CHECK_FALSE(state.IsDown(kTriggerKey));
	CHECK_FALSE(state.IsDown(kGripKey));
}

TEST_CASE("button sources reject out of range keys and sources")
{
	State state;
	REQUIRE(state.Set(Source::Physical, kTriggerKey, true));

	CHECK_FALSE(state.Set(Source::Poke, State::kKeyCount, true));
	CHECK_FALSE(state.Set(Source::Poke, (std::numeric_limits<uint32_t>::max)(), true));
	CHECK_FALSE(state.IsDown(State::kKeyCount));
	CHECK_FALSE(state.IsDown((std::numeric_limits<uint32_t>::max)()));
	CHECK_FALSE(state.Set(static_cast<Source>(99), kGripKey, true));
	CHECK(state.IsDown(kTriggerKey));
	CHECK_FALSE(state.IsDown(kGripKey));
}
