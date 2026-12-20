// SPDX-License-Identifier: GPL-3.0-or-later WITH LicenseRef-Modding-Exception
// Copyright (c) 2025 ImGuiVRHelper contributors. See COPYING and EXCEPTIONS.md.

#pragma once

namespace ImGuiVRHelper::Diagnostics
{
	void RequestBundle();

	[[nodiscard]] bool RequestPending();

	/// Write the bundle if pending; render thread only.
	void ServiceRequest();

	void WriteBundle();

	/// Name of a modifier virtual-key code ("Shift", "Ctrl", "Alt", or "no modifier").
	[[nodiscard]] const char* ModifierName(int modifierVK);
}
