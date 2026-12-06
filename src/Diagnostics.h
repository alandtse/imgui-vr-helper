// SPDX-License-Identifier: GPL-3.0-or-later WITH LicenseRef-Modding-Exception
// Copyright (c) 2025 ImGuiVRHelper contributors. See COPYING and EXCEPTIONS.md.
//
// Remote diagnostics: a single plain-text bundle explaining why the overlay is
// not visible, written to a file the user can attach to an issue.
//
// The trigger is deliberately independent of anything the helper draws. When
// the reason you need the report is that NOTHING renders -- a latched render
// path, a menu placed behind the head, a compositor layer that never appears --
// a toast, a settings button or an in-menu keybind are all unreachable. So the
// request is raised from the input hook BEFORE the render-path early-out and
// serviced on the render thread, and the result is a FILE, not UI.

#pragma once

namespace ImGuiVRHelper::Diagnostics
{
	/// Raise a pending request. Any thread; idempotent until serviced.
	void RequestBundle();

	/// True while a request is outstanding (input hook logging / UI state).
	[[nodiscard]] bool RequestPending();

	/// Write the bundle if a request is pending. Render thread only (it reads
	/// the focused client's panel texture descriptor). Cheap when idle.
	void ServiceRequest();

	/// Write the bundle unconditionally. Render thread only.
	void WriteBundle();

	/// Name of a modifier virtual-key code ("Shift", "Ctrl", "Alt"), or "no
	/// modifier" for 0. Any thread; pure. Used by the hotkey log line and the
	/// settings UI so the chord can be described without the caller duplicating
	/// the mapping.
	[[nodiscard]] const char* ModifierName(int modifierVK);
}
