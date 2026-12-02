// SPDX-License-Identifier: GPL-3.0-or-later WITH LicenseRef-Modding-Exception
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

namespace ImGuiVRHelper::ButtonSources
{
	enum class Source : uint8_t
	{
		Physical,
		Poke,
		Injected
	};

	class State
	{
	public:
		static constexpr uint32_t kKeyCount = 64;

		bool Set(Source source, uint32_t key, bool down)
		{
			const auto idx = static_cast<size_t>(source);
			if (key >= kKeyCount || idx >= m_masks.size())
				return false;
			const uint64_t bit = uint64_t{ 1 } << key;
			if (down)
				m_masks[idx] |= bit;
			else
				m_masks[idx] &= ~bit;
			return true;
		}

		[[nodiscard]] bool IsDown(uint32_t key) const
		{
			if (key >= kKeyCount)
				return false;
			const uint64_t bit = uint64_t{ 1 } << key;
			return ((m_masks[0] | m_masks[1] | m_masks[2]) & bit) != 0;
		}

		void Clear()
		{
			m_masks.fill(0);
		}

	private:
		std::array<uint64_t, 3> m_masks{};
	};
}
