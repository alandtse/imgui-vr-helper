// SPDX-License-Identifier: GPL-3.0-or-later WITH LicenseRef-Modding-Exception
// Copyright (c) 2025 ImGuiVRHelper contributors. See COPYING and EXCEPTIONS.md.

#include "pch.h"

#include "VRRecenter.h"

#include "HelperImpl.h"
#include "Overlay.h"
#include "OverlayDrag.h"
#include "internal/Detour.h"
#include "internal/OverlayPlacement.h"
#include "internal/VRUtils.h"

#include <RE/B/BSOpenVR.h>
#include <RE/P/PlayerCharacter.h>
#include <openvr.h>

#include <atomic>
#include <chrono>
#include <mutex>

namespace ImGuiVRHelper::VRRecenter
{
	namespace
	{
		using Clock = std::chrono::steady_clock;
		using PollNextEventFn = bool (*)(vr::IVRSystem*, vr::VREvent_t*, uint32_t);
		using PollNextEventWithPoseFn = bool (*)(
			vr::IVRSystem*, vr::ETrackingUniverseOrigin, vr::VREvent_t*, uint32_t, vr::TrackedDevicePose_t*);

		// CommonLibVR's vendored openvr.h predates VREvent_StandingZeroPoseReset (808);
		// SteamVR emits both 808 and VREvent_SeatedZeroPoseReset (804) on recenter.
		constexpr std::uint32_t kVREventStandingZeroPoseReset = 808;

		// Coalesce 808/804 and let GetLastPoses reflect the new origin before snapping.
		constexpr auto kRecenterSettleDelay = std::chrono::milliseconds(150);
		constexpr auto kLogDebounceWindow = std::chrono::milliseconds(300);

		PollNextEventFn g_originalPollNextEvent = nullptr;
		PollNextEventWithPoseFn g_originalPollNextEventWithPose = nullptr;
		bool g_installed = false;

		thread_local bool t_inPollHook = false;

		std::mutex g_recenterMutex;
		std::atomic<bool> g_recenterPending{ false };
		Clock::time_point g_lastResetTime{};
		Clock::time_point g_lastLogTime{};
		bool g_hasLoggedReset = false;

		void HandleVREvent(const vr::VREvent_t& ev)
		{
			if (ev.eventType != kVREventStandingZeroPoseReset &&
				ev.eventType != vr::VREvent_SeatedZeroPoseReset) {
				return;
			}

			const bool menuOpen = HelperImpl::GetSingleton().GetFocusedClientId() != 0;
			const auto now = Clock::now();
			bool shouldLog = false;
			{
				std::scoped_lock lk{ g_recenterMutex };
				g_lastResetTime = now;
				if (!g_hasLoggedReset || (now - g_lastLogTime) >= kLogDebounceWindow) {
					g_lastLogTime = now;
					g_hasLoggedReset = true;
					shouldLog = true;
				}
				if (menuOpen) {
					g_recenterPending.store(true, std::memory_order_release);
				}
			}
			if (shouldLog) {
				logs::info("VRRecenter: zero-pose reset observed (event={}, menuOpen={})",
					ev.eventType, menuOpen);
			}
		}

		bool hk_PollNextEvent(vr::IVRSystem* self, vr::VREvent_t* pEvent, uint32_t uncbVREvent)
		{
			const bool reentrant = t_inPollHook;
			t_inPollHook = true;
			const bool ok = g_originalPollNextEvent(self, pEvent, uncbVREvent);
			if (!reentrant) {
				if (ok && pEvent) {
					HandleVREvent(*pEvent);
				}
				t_inPollHook = false;
			}
			return ok;
		}

		bool hk_PollNextEventWithPose(vr::IVRSystem* self, vr::ETrackingUniverseOrigin eOrigin,
			vr::VREvent_t* pEvent, uint32_t uncbVREvent, vr::TrackedDevicePose_t* pTrackedDevicePose)
		{
			const bool reentrant = t_inPollHook;
			t_inPollHook = true;
			const bool ok = g_originalPollNextEventWithPose(
				self, eOrigin, pEvent, uncbVREvent, pTrackedDevicePose);
			if (!reentrant) {
				if (ok && pEvent) {
					HandleVREvent(*pEvent);
				}
				t_inPollHook = false;
			}
			return ok;
		}
	}

	void Install()
	{
		if (g_installed)
			return;
		auto* system = RE::BSOpenVR::GetIVRSystem();
		if (!system)
			return;

		// IVRSystem_019 vtable: 30 = PollNextEvent, 31 = PollNextEventWithPose.
		g_originalPollNextEvent = Util::DetourClassVTable<PollNextEventFn>(
			system, 30, &hk_PollNextEvent);
		g_originalPollNextEventWithPose = Util::DetourClassVTable<PollNextEventWithPoseFn>(
			system, 31, &hk_PollNextEventWithPose);
		g_installed = true;
		logs::info("VRRecenter: hooked IVRSystem::PollNextEvent / PollNextEventWithPose");
	}

	void OnFrame()
	{
		if (!g_recenterPending.load(std::memory_order_acquire))
			return;

		{
			std::scoped_lock lk{ g_recenterMutex };
			if (!g_recenterPending.load(std::memory_order_relaxed))
				return;
			if ((Clock::now() - g_lastResetTime) < kRecenterSettleDelay)
				return;
		}

		// Defer until HMD pose is valid so SetFixedToCurrentHMD never snaps to identity.
		vr::TrackedDevicePose_t hmdPose{};
		if (!Util::GetDeviceToAbsoluteTrackingPoseCompatible(
				vr::TrackingUniverseStanding, 0, &hmdPose, 1) ||
			!hmdPose.bPoseIsValid) {
			return;
		}

		g_recenterPending.store(false, std::memory_order_release);

		if (HelperImpl::GetSingleton().GetFocusedClientId() == 0)
			return;

		auto& state = Overlay::State::GetSingleton();
		if (state.dragState.dragging.load(std::memory_order_relaxed))
			return;

		auto& s = state.settings;
		if (!Overlay::IsAttachModeCompatible(Overlay::OverlayType::HMD, s.attachMode)) {
			logs::info("VRRecenter: skipped (attachMode={} has no HMD anchor)",
				static_cast<int>(s.attachMode));
			return;
		}

		float projL[4]{};
		float projR[4]{};
		const bool haveProj =
			Util::CachedProjectionRaw(vr::Eye_Left, projL[0], projL[1], projL[2], projL[3]) &&
			Util::CachedProjectionRaw(vr::Eye_Right, projR[0], projR[1], projR[2], projR[3]);
		Util::HMDSafeAreaResult safeArea;
		Util::CachedHMDSafeArea(safeArea);
		const float panelWidth = s.menuScale;
		const float panelHeight = s.menuScale * Overlay::Config::kOverlayAspect;

		Overlay::Placement::ComputeSafeWelcomeMenuOffsets(
			s.hudDepth, s.hudCoverage, panelWidth, panelHeight, safeArea, haveProj, projL, projR,
			s.hmdOffsetX, s.hmdOffsetY, s.hmdOffsetZ);

		if (s.positioningMethod == Overlay::PositioningMethod::FixedWorld) {
			OverlayDrag::SetFixedToCurrentHMD();
			state.fixedWorld.initialized = true;
			if (auto* player = RE::PlayerCharacter::GetSingleton()) {
				state.savedPlayerWorldPos = player->GetPosition();
			}
		}

		Overlay::SaveSettings();
		logs::info("VRRecenter: repositioned open menu to welcome offset ({:.3f}, {:.3f}, {:.3f})",
			s.hmdOffsetX, s.hmdOffsetY, s.hmdOffsetZ);
	}
}
