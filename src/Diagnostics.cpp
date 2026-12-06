// SPDX-License-Identifier: GPL-3.0-or-later WITH LicenseRef-Modding-Exception
// Copyright (c) 2025 ImGuiVRHelper contributors. See COPYING and EXCEPTIONS.md.
//
// Gathers live state into a Diagnostics::ReportInput and writes the bundle.
//
// WHY THIS EXISTS: "the menu does not show on my headset" is the single most
// common report, and today it produces NO log line at all -- hosting state,
// placement, the panel's D3D shape and the lens-mask-safe area are each known
// in isolation but never recorded together. The bundle is one text file a user
// can attach to an issue, requiring no RenderDoc, no devbench bridge (which is
// unreachable for normal users) and no GPU capture.
//
// Written on the RENDER thread only: it reads the focused client's texture
// descriptor, and it must not race HelperImpl's frame state.

#include "pch.h"

#include "Diagnostics.h"

#include <ShlObj.h>

#include <algorithm>
#include <ctime>
#include <filesystem>

#include "Globals.h"
#include "HelperImpl.h"
#include "InSceneOverlay.h"
#include "Overlay.h"
#include "PluginVersion.h"
#include "RuntimeOverlay.h"
#include "VRRecenter.h"
#include "internal/DiagnosticsReport.h"
#include "internal/RuntimeOverlayCore.h"
#include "internal/VRUtils.h"

namespace ImGuiVRHelper::Diagnostics
{
	namespace
	{
		/// Pending request, set from whatever thread noticed (the input hook runs
		/// on the input thread) and consumed by the render thread. A latch rather
		/// than a queue: pressing twice before the next frame is one request, and
		/// there is no useful ordering between duplicate bundles.
		std::atomic<bool> g_requested{ false };

		std::string Timestamp(bool includeTime)
		{
			const std::time_t now = std::time(nullptr);
			std::tm local{};
			localtime_s(&local, &now);
			char buf[32]{};
			std::strftime(buf, sizeof(buf), includeTime ? "%Y-%m-%d %H:%M:%S" : "%Y-%m-%d",
				&local);
			return buf;
		}

		/// std::format-style formatting for the free-form lines. Implemented with
		/// snprintf rather than <format> to match the formatter header, which the
		/// test target compiles without the C++20 <format> dependency.
		template <typename... Args>
		std::string Fmt(const char* fmt, Args... args)
		{
			char buf[512]{};
			const int written = std::snprintf(buf, sizeof(buf), fmt, args...);
			if (written <= 0)
				return {};
			return std::string(buf, static_cast<std::size_t>(
										std::min<int>(written, static_cast<int>(sizeof(buf)) - 1)));
		}

		const char* AttachModeName(Overlay::AttachMode mode)
		{
			switch (mode) {
			case Overlay::AttachMode::HMDOnly:
				return "HMDOnly";
			case Overlay::AttachMode::ControllerOnly:
				return "ControllerOnly";
			case Overlay::AttachMode::Both:
				return "Both";
			case Overlay::AttachMode::None:
				return "None";
			default:
				return "unknown";
			}
		}

		const char* PositioningName(Overlay::PositioningMethod method)
		{
			switch (method) {
			case Overlay::PositioningMethod::HMDRelative:
				return "HMDRelative (follows head)";
			case Overlay::PositioningMethod::FixedWorld:
				return "FixedWorld (stays put in tracking space)";
			default:
				return "unknown";
			}
		}

		/// DXGI format name with the raw value appended: users search for
		/// "R16G16B16A16_FLOAT" in issues, never for the enum number, but the
		/// number is what makes two reports comparable when the name is wrong.
		std::string FormatName(DXGI_FORMAT format)
		{
			const char* name = "unknown";
			switch (format) {
			case DXGI_FORMAT_UNKNOWN:
				name = "UNKNOWN";
				break;
			case DXGI_FORMAT_R8G8B8A8_UNORM:
				name = "R8G8B8A8_UNORM";
				break;
			case DXGI_FORMAT_R8G8B8A8_UNORM_SRGB:
				name = "R8G8B8A8_UNORM_SRGB";
				break;
			case DXGI_FORMAT_B8G8R8A8_UNORM:
				name = "B8G8R8A8_UNORM";
				break;
			case DXGI_FORMAT_B8G8R8A8_UNORM_SRGB:
				name = "B8G8R8A8_UNORM_SRGB";
				break;
			case DXGI_FORMAT_R16G16B16A16_FLOAT:
				name = "R16G16B16A16_FLOAT";
				break;
			case DXGI_FORMAT_R11G11B10_FLOAT:
				name = "R11G11B10_FLOAT";
				break;
			case DXGI_FORMAT_R10G10B10A2_UNORM:
				name = "R10G10B10A2_UNORM";
				break;
			default:
				break;
			}
			return std::string(name) + " (" + std::to_string(static_cast<int>(format)) + ")";
		}

		/// Where bundles go. Prefer Documents so the file lands somewhere a user
		/// can actually find and attach; fall back to the SKSE log directory the
		/// helper already writes to when the shell has no Documents folder (some
		/// stripped/modded Windows installs).
		std::filesystem::path BundleDirectory()
		{
			PWSTR documents = nullptr;
			if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_Documents, 0, nullptr, &documents)) && documents) {
				std::filesystem::path dir(documents);
				CoTaskMemFree(documents);
				std::error_code ec;
				dir = dir / L"ImGuiVRHelper";
				std::filesystem::create_directories(dir, ec);
				if (!ec)
					return dir;
			} else if (documents) {
				CoTaskMemFree(documents);
			}
			if (const auto logDir = SKSE::log::log_directory())
				return *logDir;
			return std::filesystem::current_path();
		}

		PanelReport GatherPanel(HelperImpl& helper, uint32_t focused)
		{
			PanelReport report;
			if (focused == 0) {
				report.focusedClient = "(none)";
				return report;
			}

			// Name from the client snapshot: a raw id tells a user nothing, and
			// "which mod's panel was open" is the first question in every report.
			for (const auto& snap : helper.SnapshotClients()) {
				if (snap.client_id == focused) {
					report.focusedClient = snap.name.empty() ? "client " + std::to_string(focused) : snap.name + " (id " + std::to_string(focused) + ")";
					break;
				}
			}
			if (report.focusedClient.empty())
				report.focusedClient = "id " + std::to_string(focused);

			// Peek, not Get: the report must not allocate the very texture it is
			// describing (GetClientPanelTexture can create one via
			// EnsureClientTextureLocked). "Texture: not allocated" is then a real
			// finding rather than an artifact of the act of reporting.
			auto texture = helper.PeekClientPanelTexture(focused);
			if (!texture)
				return report;

			D3D11_TEXTURE2D_DESC desc{};
			texture->GetDesc(&desc);
			report.haveTexture = true;
			report.width = desc.Width;
			report.height = desc.Height;
			report.format = FormatName(desc.Format);
			report.sampleCount = desc.SampleDesc.Count;

			// Native hosting copies the panel into a layer texture, which cannot
			// express MSAA, mips, arrays or a null format. Ask the SAME predicate
			// the copier uses so the report cannot disagree with behaviour.
			RuntimeOverlay::Core::ImageDesc image{};
			image.width = desc.Width;
			image.height = desc.Height;
			image.mipLevels = desc.MipLevels;
			image.arraySize = desc.ArraySize;
			image.sampleCount = desc.SampleDesc.Count;
			image.format = static_cast<std::uint32_t>(desc.Format);
			// Device identity is not part of what the report explains (it is
			// always the game's device), so it is passed through unchanged just
			// to let IsCopyCompatible judge the SHAPE of the image.
			image.device = Globals::IsReady() ? Globals::GetD3D().device : nullptr;
			report.copyCompatible = RuntimeOverlay::Core::IsCopyCompatible(image);
			if (!report.copyCompatible) {
				if (desc.Width == 0 || desc.Height == 0)
					report.copyReason = "panel texture has zero width or height";
				else if (desc.SampleDesc.Count != 1)
					report.copyReason = "panel is multisampled; a resolve is required";
				else if (desc.MipLevels != 1)
					report.copyReason = "panel has mip levels";
				else if (desc.ArraySize != 1)
					report.copyReason = "panel has multiple array slices";
				else if (desc.Format == DXGI_FORMAT_UNKNOWN)
					report.copyReason = "panel format is UNKNOWN";
				else
					report.copyReason = "panel image desc is not copy-compatible";
			}
			return report;
		}

		EyeReport GatherEye(vr::EVREye eye)
		{
			EyeReport report;
			float left = 0.0f, right = 0.0f, bottom = 0.0f, top = 0.0f;
			if (Util::CachedProjectionRaw(eye, left, right, bottom, top)) {
				report.haveProjection = true;
				report.proj[0] = left;
				report.proj[1] = right;
				report.proj[2] = top;
				report.proj[3] = bottom;
			}

			vr::HmdMatrix34_t eyeToHead{};
			if (Util::CachedEyeToHead(eye, eyeToHead)) {
				report.haveEyeToHead = true;
				report.offsetX = eyeToHead.m[0][3];
				report.offsetY = eyeToHead.m[1][3];
				report.offsetZ = eyeToHead.m[2][3];
				// Cant is the yaw baked into the eye's basis: atan2 of the
				// forward axis' X over -Z. Matters because a canted headset
				// (Steam Frame, Index) has a per-eye frustum, so a safe rect
				// computed as if the eyes were parallel is wrong.
				report.cantDegrees = std::atan2(eyeToHead.m[0][2], -eyeToHead.m[2][2]) * 57.2957795f;
			}

			// The cached meshes are flat vertex lists (3 points per triangle), so
			// the triangle count is size()/3. Reported per eye because a driver can
			// legitimately supply a mask for one eye only.
			Util::HMDEyeGeometry geometry{};
			if (Util::CachedHMDEyeGeometry(eye, geometry)) {
				report.maskTrianglesStandard = static_cast<int>(geometry.hiddenTris.size() / 3u);
				report.maskTrianglesInverse = static_cast<int>(geometry.inverseTris.size() / 3u);
			}
			return report;
		}
	}

	const char* ModifierName(int modifierVK)
	{
		switch (modifierVK) {
		case 0x10:
			return "Shift";
		case 0x11:
			return "Ctrl";
		case 0x12:
			return "Alt";
		case 0:
			return "no modifier";
		default:
			return "unknown modifier";
		}
	}

	void RequestBundle()
	{
		g_requested.store(true, std::memory_order_relaxed);
	}

	bool RequestPending()
	{
		return g_requested.load(std::memory_order_relaxed);
	}

	void ServiceRequest()
	{
		// Exchange rather than test-then-clear: a second press during the write
		// must not be lost, and a second bundle in the same second is harmless.
		if (!g_requested.exchange(false, std::memory_order_relaxed))
			return;
		WriteBundle();
	}

	void WriteBundle()
	{
		auto& settings = Overlay::State::GetSingleton();
		auto& helper = HelperImpl::GetSingleton();

		ReportInput in;
		in.helperVersion = IMGUI_VR_HELPER_VERSION_STRING;
		in.timestamp = Timestamp(true);

		std::string model, driver;
		if (Util::CachedHMDIdentifiers(model, driver)) {
			in.hmdModel = model;
			in.hmdDriver = driver;
		}
		float ipdMetres = 0.0f;
		bool ipdReported = false;
		if (Util::CachedIPD(ipdMetres, ipdReported)) {
			in.ipdMillimetres = ipdMetres * 1000.0f;
			in.ipdKnown = ipdReported;
		}

		in.eyes[0] = GatherEye(vr::Eye_Left);
		in.eyes[1] = GatherEye(vr::Eye_Right);

		Util::HMDSafeAreaResult safeArea{};
		if (Util::CachedHMDSafeArea(safeArea)) {
			in.safeArea.valid = true;
			in.safeArea.usedHiddenAreaMesh = safeArea.usedHiddenAreaMesh;
			in.safeArea.safeAreaFractionOfRaw = safeArea.safeAreaFractionOfRaw;
			in.safeArea.safeTangents[0] = safeArea.safeTangents.left;
			in.safeArea.safeTangents[1] = safeArea.safeTangents.right;
			in.safeArea.safeTangents[2] = safeArea.safeTangents.top;
			in.safeArea.safeTangents[3] = safeArea.safeTangents.bottom;
		}
		in.safeArea.fitEnabled = settings.settings.hudFitSafeArea;

		in.backend.requested = settings.settings.useRuntimeOverlay;
		in.backend.name = RuntimeOverlay::BackendName();
		in.backend.detected = RuntimeOverlay::BackendDetected();
		in.backend.hosting = RuntimeOverlay::IsHostingPanel();
		in.backend.statusText = RuntimeOverlay::StatusText();

		in.renderPath.disabled = InSceneOverlay::IsRenderPathDisabled();
		in.renderPath.reason = InSceneOverlay::RenderPathDisabledReason();
		in.renderPath.d3dReady = Globals::IsReady();

		in.placement.attachMode = AttachModeName(settings.settings.attachMode);
		in.placement.positioningMethod = PositioningName(settings.settings.positioningMethod);
		in.placement.offsetX = settings.settings.hmdOffsetX;
		in.placement.offsetY = settings.settings.hmdOffsetY;
		in.placement.offsetZ = settings.settings.hmdOffsetZ;

		in.panel = GatherPanel(helper, helper.GetFocusedClientId());

		// Registered clients and the settings that change what is drawn. Kept as
		// free-form lines so new facts need no struct change.
		for (const auto& snap : helper.SnapshotClients()) {
			// .c_str() is NOT optional: Fmt is a printf-style varargs helper, and
			// passing a std::string object for %s is undefined behaviour. It happens
			// to "work" on some MSVC layouts, which is exactly what makes it a trap.
			in.extraLines.push_back(Fmt("client %u '%s' v%s flags=0x%x texture=%s focus=%s HUD=%s%s%s",
				snap.client_id, snap.name.c_str(), snap.version.c_str(), snap.flags,
				snap.has_texture ? "yes" : "no",
				snap.has_focus ? "yes" : "no",
				snap.hud_compositing ? "yes" : "no",
				snap.hud_force_disabled ? " FORCE-DISABLED" : "",
				snap.has_texture ? "" : " (no panel texture)"));
		}
		in.extraLines.push_back(Fmt("settings: menuScale=%.3f hudDepth=%.3f hudCoverage=%.3f hudFitSafeArea=%s hudDepthOcclusion=%s useRuntimeOverlay=%s",
			settings.settings.menuScale, settings.settings.hudDepth, settings.settings.hudCoverage,
			settings.settings.hudFitSafeArea ? "on" : "off",
			settings.settings.hudDepthOcclusion ? "on" : "off",
			settings.settings.useRuntimeOverlay ? "on" : "off"));

		const std::string text = FormatReport(in);

		const auto dir = BundleDirectory();
		const auto stamp = Timestamp(false);
		const auto path = dir / BundleFileName(stamp);
		std::ofstream file(path, std::ios::binary | std::ios::trunc);
		if (!file) {
			logs::error("Diagnostics: could not open '{}' for writing", path.string());
			return;
		}
		file.write(text.data(), static_cast<std::streamsize>(text.size()));
		if (!file) {
			logs::error("Diagnostics: failed writing '{}'", path.string());
			return;
		}
		file.close();
		// Log the path AND the headline verdicts: the user needs somewhere to
		// look, and an issue report pasted from the log is useful without the
		// attachment.
		logs::info("Diagnostics: wrote report to '{}' (backend={} hosting={} renderPath={} focused={})",
			path.string(), in.backend.name, in.backend.hosting ? "yes" : "no",
			in.renderPath.disabled ? "DISABLED" : "ok", in.panel.focusedClient);
	}
}
