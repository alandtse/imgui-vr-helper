// SPDX-License-Identifier: GPL-3.0-or-later WITH LicenseRef-Modding-Exception
// Copyright (c) 2025 ImGuiVRHelper contributors. See COPYING and EXCEPTIONS.md.
//
// OpenVR zero-pose recenter detection and open-menu recovery.
// Hooks IVRSystem::PollNextEvent / PollNextEventWithPose without consuming
// events from Skyrim VR, watches for StandingZeroPoseReset / SeatedZeroPoseReset,
// and repositions an open HMD/FixedWorld menu to the welcome/HUD offset.

#pragma once

namespace ImGuiVRHelper::VRRecenter
{
	/// Hook IVRSystem event polling once BSOpenVR::GetIVRSystem() is ready.
	/// Idempotent; safe to call multiple times.
	void Install();

	/// Apply any settled zero-pose recenter to the currently open menu.
	/// Must be called on the render thread (DispatchFrame).
	void OnFrame();
}
