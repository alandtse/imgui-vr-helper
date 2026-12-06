// SPDX-License-Identifier: GPL-3.0-or-later WITH LicenseRef-Modding-Exception
// Copyright (c) 2025 ImGuiVRHelper contributors. See COPYING and EXCEPTIONS.md.
//
// Remote-diagnostics report: everything needed to explain "the menu does not
// appear on my headset" in ONE plain-text file a user can attach to an issue,
// with no RenderDoc, no devbench bridge and no GPU capture.
//
// Header-only and free of VR/D3D/SKSE calls on purpose: the numbers are
// gathered elsewhere (ImGuiVRHelper::Diagnostics) and handed over already
// resolved, so the wording and the "is that a problem?" verdicts are
// unit-testable without a headset. This mirrors HMDSafeArea.h/HUDGeometry.h,
// which the test target includes directly (tests link no src/*.cpp).
//
// Why not a texture dump: the lens mask and distortion are applied by the
// compositor AFTER we submit, so no capture of our own texture can ever show
// them. The mask is only known as numbers (GetHiddenAreaMesh tangents), and
// those numbers are what this report carries.

#pragma once

#include <cmath>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

namespace ImGuiVRHelper::Diagnostics
{
	/// One eye's optics, flattened for reporting.
	struct EyeReport
	{
		bool haveProjection = false;
		float proj[4] = { 0.0f, 0.0f, 0.0f, 0.0f };  ///< left, right, top, bottom tangents
		int maskTrianglesStandard = 0;               ///< k_eHiddenAreaMesh_Standard, triangle count
		int maskTrianglesInverse = 0;                ///< k_eHiddenAreaMesh_Inverse fallback
		bool haveEyeToHead = false;
		float offsetX = 0.0f;
		float offsetY = 0.0f;
		float offsetZ = 0.0f;
		float cantDegrees = 0.0f;
	};

	/// Which backend was chosen for native overlay hosting, and why.
	struct BackendReport
	{
		std::string name = "unknown";  ///< SteamVR / OpenComposite / Proxy / Headless / Unsupported / Unknown
		bool detected = false;         ///< detection has produced a verdict
		bool requested = false;        ///< user asked for useRuntimeOverlay
		bool hosting = false;          ///< runtime currently accepts the panel layer
		std::string statusText;        ///< RuntimeOverlay::StatusText()
		std::string declineReason;     ///< why hosting is off, when known
	};

	/// In-scene render path state. A latched fault means NOTHING the helper
	/// draws reaches the game, so a report taken in that state explains a
	/// totally blank overlay.
	struct RenderPathReport
	{
		bool disabled = false;
		std::string reason;  ///< latch reason, empty when healthy
		bool d3dReady = false;
	};

	/// Placement of the panel relative to the head.
	struct PlacementReport
	{
		std::string attachMode = "unknown";         ///< HMDOnly / ControllerOnly / Both / None
		std::string positioningMethod = "unknown";  ///< FixedWorld / FollowHMD
		float offsetX = 0.0f;
		float offsetY = 0.0f;
		float offsetZ = 0.0f;
		bool offsetClamped = false;  ///< the stored offset had to be clamped into the visible range
	};

	/// The focused panel's D3D resource shape. The single most common cause of
	/// "menus never appear on a new headset" that logs nothing today: a format
	/// or sample count the runtime cannot accept, or a native-hosting copy that
	/// cannot be expressed as a shared overlay texture.
	struct PanelReport
	{
		bool haveTexture = false;
		unsigned int width = 0;
		unsigned int height = 0;
		std::string format = "unknown";
		unsigned int sampleCount = 1;
		bool copyCompatible = true;  ///< Core::IsCopyCompatible on the panel desc
		std::string copyReason;      ///< why not, when copyCompatible is false
		std::string focusedClient = "(none)";
	};

	/// HUD optics summary, i.e. the safe-area computation that decides whether
	/// HUD content is clipped by the lens mask.
	struct SafeAreaReport
	{
		bool valid = false;
		bool usedHiddenAreaMesh = false;
		float safeAreaFractionOfRaw = 0.0f;  ///< 0..1
		float safeTangents[4] = { 0.0f, 0.0f, 0.0f, 0.0f };
		bool fitEnabled = true;  ///< settings.hudFitSafeArea
	};

	struct ReportInput
	{
		std::string helperVersion = "unknown";
		std::string timestamp;  ///< caller-supplied human timestamp; empty omits the line
		std::string hmdModel = "unknown";
		std::string hmdDriver = "unknown";
		float ipdMillimetres = 0.0f;
		bool ipdKnown = false;

		EyeReport eyes[2];
		BackendReport backend;
		RenderPathReport renderPath;
		PlacementReport placement;
		PanelReport panel;
		SafeAreaReport safeArea;

		/// Free-form extra lines appended verbatim, already formatted by the
		/// caller (registered clients, relevant settings, environment). Kept
		/// out of the structured report so new facts need no struct change.
		std::vector<std::string> extraLines;
	};

	namespace detail
	{
		constexpr float kRadToDeg = 57.2957795f;

		/// A value that is safe to printf: non-finite floats would otherwise
		/// print "nan"/"inf" and read like corruption rather than the missing
		/// data they actually represent.
		inline float Safe(float v)
		{
			return std::isfinite(v) ? v : 0.0f;
		}

		/// tan(angle) -> degrees. OpenVR reports projection tangents, but users
		/// compare against the FOV their headset vendor quotes, so show both.
		inline float TangentToDegrees(float tangent)
		{
			return std::atan(tangent) * kRadToDeg;
		}

		inline std::string VFormat(const char* fmt, va_list args)
		{
			va_list copy;
			va_copy(copy, args);
			const int needed = std::vsnprintf(nullptr, 0, fmt, copy);
			va_end(copy);
			if (needed <= 0)
				return {};
			std::string out(static_cast<size_t>(needed), '\0');
			std::vsnprintf(out.data(), static_cast<size_t>(needed) + 1, fmt, args);
			return out;
		}

		inline std::string Format(const char* fmt, ...)
		{
			va_list args;
			va_start(args, fmt);
			std::string out = VFormat(fmt, args);
			va_end(args);
			return out;
		}

		/// Indent every body line so sections scan as blocks.
		inline std::string Line(const char* fmt, ...)
		{
			va_list args;
			va_start(args, fmt);
			std::string out = VFormat(fmt, args);
			va_end(args);
			return "  " + out + "\n";
		}

		inline std::string Verdict(const char* fmt, ...)
		{
			va_list args;
			va_start(args, fmt);
			std::string out = VFormat(fmt, args);
			va_end(args);
			return "    -> " + out + "\n";
		}
	}

	/// File name for the bundle, e.g. "ImGuiVRHelper-diagnostics-2026-12-05.txt".
	/// `stamp` is a pre-formatted "YYYY-MM-DD[-HHMMSS]" string.
	inline std::string BundleFileName(const std::string& stamp)
	{
		return "ImGuiVRHelper-diagnostics-" +
		       (stamp.empty() ? std::string("unknown-time") : stamp) + ".txt";
	}

	/// Render the report as plain text (ASCII, LF endings, no ANSI).
	///
	/// Each section states the observed value AND, where the value indicates a
	/// known failure mode, a short "-> meaning" verdict, so a user pasting this
	/// into an issue gets an answer rather than a wall of numbers. Verdicts only
	/// fire on unambiguous conditions: an unusual-but-valid headset must never
	/// be reported as broken.
	inline std::string FormatReport(const ReportInput& in)
	{
		using namespace detail;

		std::string out;
		out.reserve(4096);

		// ---- Header -----------------------------------------------------
		out += "ImGuiVRHelper diagnostics report\n";
		out += "================================\n";
		out += Line("Helper version: %s", in.helperVersion.empty() ? "unknown" : in.helperVersion.c_str());
		if (!in.timestamp.empty())
			out += Line("Generated: %s", in.timestamp.c_str());
		out += "\n";

		// ---- Headset ----------------------------------------------------
		out += "HEADSET\n";
		out += Line("Model:  %s", in.hmdModel.empty() ? "unknown" : in.hmdModel.c_str());
		out += Line("Driver: %s", in.hmdDriver.empty() ? "unknown" : in.hmdDriver.c_str());
		if (in.ipdKnown)
			out += Line("IPD:    %.2f mm", Safe(in.ipdMillimetres));
		else
			out += Line("IPD:    unavailable (runtime did not report it)");

		const char* eyeNames[2] = { "Left", "Right" };
		for (int e = 0; e < 2; ++e) {
			const auto& eye = in.eyes[e];
			if (!eye.haveProjection) {
				out += Line("%s eye: no projection reported", eyeNames[e]);
				continue;
			}
			out += Line("%s eye: tan=(%.4f, %.4f, %.4f, %.4f)  fov=(%.1f, %.1f, %.1f, %.1f) deg",
				eyeNames[e],
				Safe(eye.proj[0]), Safe(eye.proj[1]), Safe(eye.proj[2]), Safe(eye.proj[3]),
				TangentToDegrees(Safe(eye.proj[0])), TangentToDegrees(Safe(eye.proj[1])),
				TangentToDegrees(Safe(eye.proj[2])), TangentToDegrees(Safe(eye.proj[3])));
			if (eye.haveEyeToHead) {
				out += Line("%s eye: offset=(%.4f, %.4f, %.4f) m  cant=%.2f deg",
					eyeNames[e], Safe(eye.offsetX), Safe(eye.offsetY), Safe(eye.offsetZ),
					Safe(eye.cantDegrees));
			} else {
				out += Line("%s eye: eye-to-head transform unavailable", eyeNames[e]);
			}
			out += Line("%s eye: hidden-area mesh triangles std=%d inverse=%d",
				eyeNames[e], eye.maskTrianglesStandard, eye.maskTrianglesInverse);

			// A headset reporting no mask is not broken (some runtimes
			// legitimately return empty meshes), but safe-area fitting then
			// degrades to the raw frustum, which is worth stating outright.
			if (eye.maskTrianglesStandard == 0 && eye.maskTrianglesInverse == 0)
				out += Verdict("no lens mask reported for this eye; HUD fitting uses the raw frustum");
		}
		out += "\n";

		// ---- Safe area ---------------------------------------------------
		out += "SAFE AREA (binocular unmasked view)\n";
		if (!in.safeArea.valid) {
			out += Line("Computation: unavailable");
			out += Verdict("nothing could be derived from the runtime's optics; HUD stays on the raw frustum");
		} else {
			out += Line("Source: %s", in.safeArea.usedHiddenAreaMesh ? "hidden-area mesh" : "raw frustum (no mask)");
			out += Line("Safe rect covers %.1f%% of the raw frustum area",
				Safe(in.safeArea.safeAreaFractionOfRaw) * 100.0f);
			out += Line("Safe tangents: (%.4f, %.4f, %.4f, %.4f)",
				Safe(in.safeArea.safeTangents[0]), Safe(in.safeArea.safeTangents[1]),
				Safe(in.safeArea.safeTangents[2]), Safe(in.safeArea.safeTangents[3]));
			out += Line("Fit HUD inside safe area: %s", in.safeArea.fitEnabled ? "on" : "OFF");
			if (!in.safeArea.fitEnabled)
				out += Verdict("fitting is off; content near the edges may fall outside the lens mask");
			else if (in.safeArea.safeAreaFractionOfRaw > 0.0f &&
					 in.safeArea.safeAreaFractionOfRaw < 0.45f)
				out += Verdict("unusually small unmasked area; the HUD will look visibly inset");
		}
		out += "\n";

		// ---- Backend / hosting -------------------------------------------
		out += "NATIVE OVERLAY HOSTING (useRuntimeOverlay)\n";
		out += Line("Requested: %s", in.backend.requested ? "yes" : "no");
		out += Line("Detected backend: %s%s",
			in.backend.name.empty() ? "unknown" : in.backend.name.c_str(),
			in.backend.detected ? "" : " (not yet detected)");
		out += Line("Currently hosting panel: %s", in.backend.hosting ? "yes" : "no");
		if (!in.backend.statusText.empty())
			out += Line("Status: %s", in.backend.statusText.c_str());
		if (!in.backend.declineReason.empty())
			out += Line("Declined because: %s", in.backend.declineReason.c_str());

		// The consequential combination: hosting on means the in-scene panel
		// pass is skipped, so an uncomposited layer shows as "welcome screen
		// visible, no menus" with no error anywhere.
		if (in.backend.hosting)
			out += Verdict(
				"menus are a NATIVE compositor layer; if invisible, the layer is submitted "
				"but not composited/placed (see PLACEMENT)");
		else if (in.backend.requested)
			out += Verdict("menus are drawn IN-SCENE (the fallback, not a failure)");
		out += "\n";

		// ---- Render path -------------------------------------------------
		out += "IN-SCENE RENDER PATH\n";
		out += Line("D3D11 captured: %s", in.renderPath.d3dReady ? "yes" : "no");
		out += Line("Render path latched off: %s", in.renderPath.disabled ? "YES" : "no");
		if (in.renderPath.disabled) {
			out += Line("Reason: %s",
				in.renderPath.reason.empty() ? "(none recorded)" : in.renderPath.reason.c_str());
			out += Verdict(
				"THE HELPER IS DRAWING NOTHING THIS SESSION. Every other panel section is "
				"moot until this is resolved; restart after fixing the cause");
		} else if (!in.renderPath.d3dReady) {
			out += Verdict("D3D was never captured; the helper cannot render at all");
		}
		out += "\n";

		// ---- Placement ---------------------------------------------------
		out += "PLACEMENT\n";
		out += Line("Attach mode: %s", in.placement.attachMode.empty() ? "unknown" : in.placement.attachMode.c_str());
		out += Line("Positioning: %s", in.placement.positioningMethod.empty() ? "unknown" : in.placement.positioningMethod.c_str());
		out += Line("Stored offset from head: (%.3f, %.3f, %.3f) m",
			Safe(in.placement.offsetX), Safe(in.placement.offsetY), Safe(in.placement.offsetZ));
		if (in.placement.offsetClamped)
			out += Verdict("the stored offset was outside the sane range and has been clamped");

		// -Z is forward in head-local space, so Z >= 0 puts the panel level with
		// or behind the viewer: a classic "it opened but I cannot see it" state
		// that previously produced no log line at all.
		if (std::isfinite(in.placement.offsetZ) && in.placement.offsetZ >= 0.0f)
			out += Verdict("panel sits BEHIND the head (+Z); it will not be visible in front of you");
		else if (std::isfinite(in.placement.offsetZ) && in.placement.offsetZ > -0.25f)
			out += Verdict("panel is very close (<25 cm); most lenses cannot focus that near");
		if (std::isfinite(in.placement.offsetY) && std::fabs(in.placement.offsetY) > 1.0f)
			out += Verdict("panel is more than a metre above/below eye level");
		out += "\n";

		// ---- Panel resource ----------------------------------------------
		out += "PANEL TEXTURE\n";
		out += Line("Focused client: %s", in.panel.focusedClient.empty() ? "(none)" : in.panel.focusedClient.c_str());
		if (!in.panel.haveTexture) {
			out += Line("Texture: not allocated");
			out += Verdict("no panel texture exists, so nothing can be composited");
		} else {
			out += Line("Texture: %ux%u %s samples=%u",
				in.panel.width, in.panel.height,
				in.panel.format.empty() ? "unknown" : in.panel.format.c_str(),
				in.panel.sampleCount);
			out += Line("Copy-compatible as overlay layer: %s", in.panel.copyCompatible ? "yes" : "NO");
			if (!in.panel.copyCompatible) {
				if (!in.panel.copyReason.empty())
					out += Line("Reason: %s", in.panel.copyReason.c_str());
				out += Verdict(
					"this texture cannot be handed to the compositor; native hosting declines "
					"and the helper falls back to in-scene drawing");
			}
			if (in.panel.sampleCount > 1)
				out += Verdict("multisampled panel requires a resolve before it can be a layer texture");
		}
		out += "\n";

		// ---- Extras ------------------------------------------------------
		if (!in.extraLines.empty()) {
			out += "ADDITIONAL STATE\n";
			for (const auto& line : in.extraLines) {
				out += "  ";
				out += line;
				out += "\n";
			}
			out += "\n";
		}

		out += "End of report.\n";
		return out;
	}
}
