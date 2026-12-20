// SPDX-License-Identifier: GPL-3.0-or-later WITH LicenseRef-Modding-Exception
// Copyright (c) 2025 ImGuiVRHelper contributors. See COPYING and EXCEPTIONS.md.
//
// Lifted from skyrim-community-shaders/src/Utils/VRUtils.cpp with
// relicensing under GPL-3.0-or-later WITH the modding exception.

#include "pch.h"

#include "VRUtils.h"

#include <RE/B/BSOpenVR.h>

#include <atomic>
#include <cmath>
#include <cstring>
#include <mutex>
#include <string>

namespace ImGuiVRHelper::Util
{
	namespace
	{
		// VR property cache.
		//
		// IVRSystem property reads (eye-to-head, projection, IPD, controller
		// role) lock vrclient's CClientPropertyManager — and the GAME itself
		// touches that lock from BOTH the input thread (PollInputDevices) and
		// the render thread (MistMenu / BSOpenVR::Unk_0B). So there is no "safe
		// thread" to add these calls on; what keeps us safe is FREQUENCY. We
		// query them rarely — static props exactly once, controller indices at a
		// low rate — matching open-shaders (which never CTDs). GetLastPoses
		// (IVRCompositor, a different lock) is the only per-frame VR call.
		struct VRStaticCache
		{
			std::atomic<bool> ready{ false };
			std::mutex initMutex;
			vr::HmdMatrix34_t eyeToHead[2]{};
			float proj[2][4]{};  // [eye] = {left, right, bottom, top}
			HMDEyeGeometry eyes[2]{};
			HMDSafeAreaResult safeArea{};
			std::string modelName;
			std::string trackingSystem;
			std::atomic<float> ipd{ 0.064f };  // average human IPD until populated
			// False when the 64 mm fallback is in use, so diagnostics can label
			// it an assumption instead of reporting it as the user's IPD.
			std::atomic<bool> ipdReported{ false };
		};
		VRStaticCache g_static;

		std::vector<Point2D> CopyHiddenAreaMesh(
			vr::IVRSystem* system, vr::EVREye eye, vr::EHiddenAreaMeshType type)
		{
			const vr::HiddenAreaMesh_t mesh = system->GetHiddenAreaMesh(eye, type);
			std::vector<Point2D> out;
			if (!mesh.pVertexData || mesh.unTriangleCount == 0)
				return out;
			// Sanity cap against malformed driver counts before reserving.
			constexpr uint32_t kMaxTris = 65536;
			const uint32_t triCount = std::min(mesh.unTriangleCount, kMaxTris);
			out.resize(static_cast<std::size_t>(triCount) * 3);
			for (std::size_t i = 0; i < out.size(); ++i) {
				out[i] = { mesh.pVertexData[i].v[0], mesh.pVertexData[i].v[1] };
			}
			return out;
		}

		std::string ReadHmdStringProp(vr::IVRSystem* system, vr::ETrackedDeviceProperty prop)
		{
			char buf[vr::k_unMaxPropertyStringSize]{};
			vr::ETrackedPropertyError err = vr::TrackedProp_UnknownProperty;
			const uint32_t len = system->GetStringTrackedDeviceProperty(
				vr::k_unTrackedDeviceIndex_Hmd, prop, buf, sizeof(buf), &err);
			if (err != vr::TrackedProp_Success || len == 0)
				return {};
			buf[sizeof(buf) - 1] = '\0';
			return std::string(buf);
		}

		void LogHmdOpticsDiagnostics(const VRStaticCache& c, float ipdMeters)
		{
			constexpr float kRadToDeg = 57.2957795f;
			const auto fovDeg = [](float t) { return std::atan(t) * kRadToDeg; };
			const char* eyeNames[2] = { "Left", "Right" };

			logs::info("HMD optics cache ready: model='{}' driver='{}' IPD={:.2f}mm",
				c.modelName.empty() ? "unknown" : c.modelName,
				c.trackingSystem.empty() ? "unknown" : c.trackingSystem,
				ipdMeters * 1000.0f);

			for (int e = 0; e < 2; ++e) {
				const auto& g = c.eyes[e];
				float minU = 1.0f, maxU = 0.0f, minV = 1.0f, maxV = 0.0f;
				for (const auto& pt : g.hiddenTris) {
					minU = std::min(minU, pt.x);
					maxU = std::max(maxU, pt.x);
					minV = std::min(minV, pt.y);
					maxV = std::max(maxV, pt.y);
				}
				const std::size_t stdTris = g.hiddenTris.size() / 3;
				const std::size_t invTris = g.inverseTris.size() / 3;
				logs::info(
					"HMD eye[{}]: proj=({:.4f}, {:.4f}, {:.4f}, {:.4f}) fovDeg=({:.1f}, {:.1f}, {:.1f}, {:.1f}) "
					"offset=({:.4f}, {:.4f}, {:.4f}) cant={:.2f}deg maskTris(std={}, inv={}) maskUV=[{:.3f}..{:.3f}, {:.3f}..{:.3f}]",
					eyeNames[e],
					g.proj[0], g.proj[1], g.proj[2], g.proj[3],
					fovDeg(g.proj[0]), fovDeg(g.proj[1]), fovDeg(g.proj[2]), fovDeg(g.proj[3]),
					g.eyeToHead[0][3], g.eyeToHead[1][3], g.eyeToHead[2][3],
					c.safeArea.eyeCantDeg[e],
					stdTris, invTris,
					stdTris > 0 ? minU : 0.0f, stdTris > 0 ? maxU : 0.0f,
					stdTris > 0 ? minV : 0.0f, stdTris > 0 ? maxV : 0.0f);
			}

			if (c.safeArea.valid) {
				const auto& s = c.safeArea.safeTangents;
				const auto& r = c.safeArea.rawUnionTangents;
				logs::info(
					"HMD binocular safe area (mask={}): safeTan=({:.4f}, {:.4f}, {:.4f}, {:.4f}) "
					"rawUnionTan=({:.4f}, {:.4f}, {:.4f}, {:.4f}) areaFraction={:.1f}% "
					"rawScreenUV=[{:.3f}..{:.3f}, {:.3f}..{:.3f}]",
					c.safeArea.usedHiddenAreaMesh ? "active" : "empty",
					s.left, s.right, s.bottom, s.top,
					r.left, r.right, r.bottom, r.top,
					c.safeArea.safeAreaFractionOfRaw * 100.0f,
					c.safeArea.rawUvMinX, c.safeArea.rawUvMaxX,
					c.safeArea.rawUvMinY, c.safeArea.rawUvMaxY);
			} else {
				logs::warn("HMD binocular safe area computation produced no overlap; falling back to raw frustum");
			}
		}

		// Left / right controller device indices, refreshed at a low rate so
		// controller (dis)connect and hand-swap are picked up without per-frame
		// vrclient traffic.
		std::atomic<std::uint32_t> g_leftIndex{ vr::k_unTrackedDeviceIndexInvalid };
		std::atomic<std::uint32_t> g_rightIndex{ vr::k_unTrackedDeviceIndexInvalid };
		std::atomic<int> g_indexRefreshCountdown{ 0 };
		constexpr int kIndexRefreshInterval = 90;  // ~ every 90 lookups

		// IPD from the HMD: direct property, then eye-to-head separation, then
		// the average human IPD (64mm). `reported` distinguishes the first two
		// (a real measurement) from the fallback, because a diagnostics report
		// that prints 64.00 mm as fact is worse than printing "assumed".
		float ComputeIPD(vr::IVRSystem* system, bool& reported)
		{
			reported = false;
			vr::ETrackedPropertyError error = vr::TrackedProp_UnknownProperty;
			float ipd = system->GetFloatTrackedDeviceProperty(
				vr::k_unTrackedDeviceIndex_Hmd, vr::Prop_UserIpdMeters_Float, &error);
			if (error == vr::TrackedProp_Success && ipd > 0.0f && ipd < 0.1f) {
				reported = true;
				return ipd;
			}

			vr::HmdMatrix34_t leftEye = system->GetEyeToHeadTransform(vr::Eye_Left);
			vr::HmdMatrix34_t rightEye = system->GetEyeToHeadTransform(vr::Eye_Right);
			float eyeSeparation = std::abs(leftEye.m[0][3] - rightEye.m[0][3]);
			if (eyeSeparation > 0.0f && eyeSeparation < 0.1f) {
				reported = true;
				return eyeSeparation;
			}

			return 0.064f;
		}

		// Populate the one-time static cache (a single short burst of IVRSystem
		// reads, like open-shaders' InstallSubmitHook). Returns true once ready.
		bool EnsureStaticCache()
		{
			if (g_static.ready.load(std::memory_order_acquire))
				return true;
			std::scoped_lock lock(g_static.initMutex);
			if (g_static.ready.load(std::memory_order_relaxed))
				return true;
			auto* openvr = RE::BSOpenVR::GetSingleton();
			if (!openvr || !openvr->vrSystem)
				return false;
			auto* system = openvr->vrSystem;
			for (int e = 0; e < 2; ++e) {
				const auto eye = static_cast<vr::EVREye>(e);
				g_static.eyeToHead[e] = system->GetEyeToHeadTransform(eye);
				system->GetProjectionRaw(eye, &g_static.proj[e][0], &g_static.proj[e][1],
					&g_static.proj[e][2], &g_static.proj[e][3]);
				g_static.eyes[e].proj[0] = g_static.proj[e][0];
				g_static.eyes[e].proj[1] = g_static.proj[e][1];
				g_static.eyes[e].proj[2] = g_static.proj[e][2];
				g_static.eyes[e].proj[3] = g_static.proj[e][3];
				std::memcpy(g_static.eyes[e].eyeToHead, g_static.eyeToHead[e].m, sizeof(g_static.eyeToHead[e].m));
				g_static.eyes[e].hiddenTris = CopyHiddenAreaMesh(system, eye, vr::k_eHiddenAreaMesh_Standard);
				g_static.eyes[e].inverseTris = CopyHiddenAreaMesh(system, eye, vr::k_eHiddenAreaMesh_Inverse);
			}
			bool ipdReported = false;
			const float ipd = ComputeIPD(system, ipdReported);
			g_static.ipd.store(ipd, std::memory_order_relaxed);
			g_static.ipdReported.store(ipdReported, std::memory_order_relaxed);
			g_static.modelName = ReadHmdStringProp(system, vr::Prop_ModelNumber_String);
			g_static.trackingSystem = ReadHmdStringProp(system, vr::Prop_TrackingSystemName_String);
			g_static.safeArea = ComputeSafeArea(g_static.eyes[0], g_static.eyes[1], 1.0f, 128);
			LogHmdOpticsDiagnostics(g_static, ipd);
			g_static.ready.store(true, std::memory_order_release);
			return true;
		}

		// Refresh the cached left/right indices at most once per
		// kIndexRefreshInterval calls (2 vrclient lookups, low frequency).
		void MaybeRefreshControllerIndices()
		{
			if (g_indexRefreshCountdown.fetch_sub(1, std::memory_order_relaxed) > 0)
				return;
			g_indexRefreshCountdown.store(kIndexRefreshInterval, std::memory_order_relaxed);

			auto* openvr = RE::BSOpenVR::GetSingleton();
			if (!openvr || !openvr->vrSystem)
				return;
			auto* system = openvr->vrSystem;
			g_leftIndex.store(system->GetTrackedDeviceIndexForControllerRole(
								  vr::TrackedControllerRole_LeftHand),
				std::memory_order_relaxed);
			g_rightIndex.store(system->GetTrackedDeviceIndexForControllerRole(
								   vr::TrackedControllerRole_RightHand),
				std::memory_order_relaxed);
		}

		// Controller "tip" transform cache, one slot per possible tracked
		// device index. `attempted` gates re-querying: a failed lookup (no
		// render model name yet, e.g. right after connect) retries on the
		// next call, but once IVRRenderModels has actually answered --
		// success or a definitive "no tip component" -- there is nothing left
		// to learn for this device while it stays connected, so it's never
		// touched again.
		struct TipCacheEntry
		{
			std::atomic<bool> attempted{ false };
			std::atomic<bool> valid{ false };
			vr::HmdMatrix34_t localToDevice{};
		};
		TipCacheEntry g_tipCache[vr::k_unMaxTrackedDeviceCount];

		bool EnsureControllerTipCache(vr::TrackedDeviceIndex_t index)
		{
			if (index >= vr::k_unMaxTrackedDeviceCount)
				return false;
			auto& entry = g_tipCache[index];
			if (entry.attempted.load(std::memory_order_acquire))
				return entry.valid.load(std::memory_order_relaxed);

			auto* openvr = RE::BSOpenVR::GetSingleton();
			if (!openvr || !openvr->vrSystem)
				return false;  // OpenVR not up yet -- don't latch, retry later

			char renderModelName[vr::k_unMaxPropertyStringSize] = {};
			vr::ETrackedPropertyError propErr = vr::TrackedProp_UnknownProperty;
			const uint32_t nameLen = openvr->vrSystem->GetStringTrackedDeviceProperty(
				index, vr::Prop_RenderModelName_String, renderModelName,
				sizeof(renderModelName), &propErr);
			if (propErr != vr::TrackedProp_Success || nameLen == 0)
				return false;  // e.g. device not yet fully connected -- retry later

			auto* models = RE::BSOpenVR::GetIVRRenderModels();
			// A definitive answer from here on: no IVRRenderModels at all
			// (OpenComposite, the headless null-driver harness), or this model
			// genuinely has no "tip" component. Either way, latch -- there's
			// nothing that changes while this device stays connected.
			entry.attempted.store(true, std::memory_order_relaxed);
			if (!models)
				return false;

			// GetComponentState's own doc: static components (unlike buttons/
			// triggers) return a consistent value independent of controller
			// state, so zeroed dummy state is correct here, not a shortcut.
			vr::VRControllerState_t dummyState{};
			vr::RenderModel_ControllerMode_State_t dummyMode{};
			vr::RenderModel_ComponentState_t component{};
			if (!models->GetComponentState(renderModelName, vr::k_pch_Controller_Component_Tip,
					&dummyState, &dummyMode, &component)) {
				return false;
			}

			entry.localToDevice = component.mTrackingToComponentLocal;
			entry.valid.store(true, std::memory_order_relaxed);
			return true;
		}
	}

	bool CachedEyeToHead(vr::EVREye eye, vr::HmdMatrix34_t& out)
	{
		if (!EnsureStaticCache())
			return false;
		out = g_static.eyeToHead[static_cast<int>(eye)];
		return true;
	}

	bool CachedControllerTipLocal(vr::TrackedDeviceIndex_t index, vr::HmdMatrix34_t& out)
	{
		if (!EnsureControllerTipCache(index))
			return false;
		out = g_tipCache[index].localToDevice;
		return true;
	}

	bool CachedProjectionRaw(vr::EVREye eye, float& left, float& right, float& bottom, float& top)
	{
		if (!EnsureStaticCache())
			return false;
		const int e = static_cast<int>(eye);
		left = g_static.proj[e][0];
		right = g_static.proj[e][1];
		bottom = g_static.proj[e][2];
		top = g_static.proj[e][3];
		return true;
	}

	bool CachedIPD(float& outMetres, bool& outReported)
	{
		if (!EnsureStaticCache())
			return false;
		outMetres = g_static.ipd.load(std::memory_order_relaxed);
		outReported = g_static.ipdReported.load(std::memory_order_relaxed);
		return true;
	}

	bool CachedHMDSafeArea(HMDSafeAreaResult& out)
	{
		if (!EnsureStaticCache())
			return false;
		out = g_static.safeArea;
		return true;
	}

	bool CachedHMDEyeGeometry(vr::EVREye eye, HMDEyeGeometry& out)
	{
		if (!EnsureStaticCache())
			return false;
		const int e = (eye == vr::Eye_Right) ? 1 : 0;
		out = g_static.eyes[e];
		return true;
	}

	bool CachedHMDIdentifiers(std::string& outModel, std::string& outDriver)
	{
		if (!EnsureStaticCache())
			return false;
		outModel = g_static.modelName;
		outDriver = g_static.trackingSystem;
		return true;
	}

	OpenVRContext::OpenVRContext()
	{
		openvr = RE::BSOpenVR::GetSingleton();
		if (openvr) {
			system = openvr->vrSystem;
			overlay = RE::BSOpenVR::GetIVROverlayFromContext(&openvr->vrContext);
		}
	}

	vr::HmdMatrix34_t ComputeOverlayTransformFromHMD(float offsetX, float offsetY, float offsetZ)
	{
		// Identity, used as the early-return fallback so callers never see
		// uninitialized matrix elements.
		vr::HmdMatrix34_t transform = {};
		transform.m[0][0] = 1.0f;
		transform.m[1][1] = 1.0f;
		transform.m[2][2] = 1.0f;

		auto* openvr = RE::BSOpenVR::GetSingleton();
		if (!openvr)
			return transform;

		auto* system = openvr->vrSystem;
		if (!system)
			return transform;

		vr::TrackedDevicePose_t hmdPose;
		if (!GetDeviceToAbsoluteTrackingPoseCompatible(
				vr::TrackingUniverseStanding, 0, &hmdPose, 1)) {
			return transform;
		}
		if (!hmdPose.bPoseIsValid)
			return transform;

		transform = hmdPose.mDeviceToAbsoluteTracking;

		// Apply offsets in HMD local space.
		transform.m[0][3] += transform.m[0][0] * offsetX + transform.m[0][1] * offsetY + transform.m[0][2] * offsetZ;
		transform.m[1][3] += transform.m[1][0] * offsetX + transform.m[1][1] * offsetY + transform.m[1][2] * offsetZ;
		transform.m[2][3] += transform.m[2][0] * offsetX + transform.m[2][1] * offsetY + transform.m[2][2] * offsetZ;

		return transform;
	}

	vr::HmdMatrix34_t CreateControllerOverlayTransform(
		float offsetX, float offsetY, float offsetZ,
		float width, float height)
	{
		// Same shape SCS uses (Utils/VRUtils.cpp:CreateControllerOverlayTransform):
		// width on m[0][0], height on m[1][1], identity Z, offset on the
		// last column. SteamVR multiplies the result against the parent
		// device pose internally.
		vr::HmdMatrix34_t transform{};
		transform.m[0][0] = width;
		transform.m[0][3] = offsetX;
		transform.m[1][1] = height;
		transform.m[1][3] = offsetY;
		transform.m[2][2] = 1.0f;
		transform.m[2][3] = offsetZ;
		return transform;
	}

	vr::TrackedDeviceIndex_t GetControllerIndexForDevice(InputDeviceType device, bool isLeftHanded)
	{
		// Returns the low-rate-cached left/right index (refreshed at most once
		// per kIndexRefreshInterval calls) — at most 2 vrclient lookups every
		// ~90 calls rather than a 64-device scan every frame.
		MaybeRefreshControllerIndices();

		const bool wantLeft = (device == InputDeviceType::Primary) ? isLeftHanded : !isLeftHanded;
		return wantLeft ? g_leftIndex.load(std::memory_order_relaxed) : g_rightIndex.load(std::memory_order_relaxed);
	}

	bool GetControllerWorldMatrix(vr::TrackedDeviceIndex_t index, float out[3][4])
	{
		OpenVRContext ctx;
		if (!ctx.IsValid())
			return false;

		vr::TrackedDevicePose_t poses[vr::k_unMaxTrackedDeviceCount];
		if (!GetDeviceToAbsoluteTrackingPoseCompatible(
				vr::TrackingUniverseStanding, 0, poses, vr::k_unMaxTrackedDeviceCount)) {
			return false;
		}
		if (!poses[index].bPoseIsValid)
			return false;

		for (int i = 0; i < 3; ++i)
			for (int j = 0; j < 4; ++j)
				out[i][j] = poses[index].mDeviceToAbsoluteTracking.m[i][j];
		return true;
	}

	bool GetDeviceToAbsoluteTrackingPoseCompatible(
		vr::ETrackingUniverseOrigin /*eOrigin*/,
		float /*fPredictedSecondsToPhotonsFromNow*/,
		vr::TrackedDevicePose_t* pTrackedDevicePoseArray,
		uint32_t unTrackedDevicePoseArrayCount)
	{
		OpenVRContext ctx;
		if (!ctx.IsValid())
			return false;

		auto* compositor = RE::BSOpenVR::GetIVRCompositor();
		if (!compositor && ctx.openvr) {
			compositor = ctx.openvr->vrContext.vrCompositor;
		}
		if (!compositor)
			return false;

		// Only ever read the last submitted pose snapshot. GetLastPoses is safe to
		// call from any thread; WaitGetPoses is the compositor's per-frame sync
		// handshake and must be called by exactly one owner (the game's render
		// loop) once per frame. Calling it from our hooks injects a second runtime
		// handshake into vrclient's IPC, which races the game's input thread and
		// throws std::system_error("device or resource busy"). If GetLastPoses has
		// no frame yet (e.g. early startup), the caller tolerates a missing pose.

		// For single-device requests, use a full pose array internally — keeps
		// OpenComposite happy.
		if (unTrackedDevicePoseArrayCount == 1) {
			vr::TrackedDevicePose_t allPoses[vr::k_unMaxTrackedDeviceCount];
			auto error = compositor->GetLastPoses(allPoses, vr::k_unMaxTrackedDeviceCount, nullptr, 0);
			if (error == vr::VRCompositorError_None) {
				pTrackedDevicePoseArray[0] = allPoses[0];
				return true;
			}
			return false;
		}

		auto error = compositor->GetLastPoses(pTrackedDevicePoseArray, unTrackedDevicePoseArrayCount, nullptr, 0);
		return error == vr::VRCompositorError_None;
	}

	float GetIPDFromHMD()
	{
		// One-time cached; defaults to the average human IPD (64mm) until the
		// static cache is populated.
		EnsureStaticCache();
		return g_static.ipd.load(std::memory_order_relaxed);
	}
}
