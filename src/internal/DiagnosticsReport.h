// SPDX-License-Identifier: GPL-3.0-or-later WITH LicenseRef-Modding-Exception
// Copyright (c) 2025 ImGuiVRHelper contributors. See COPYING and EXCEPTIONS.md.

#pragma once

#include <cmath>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

namespace ImGuiVRHelper::Diagnostics
{
	struct EyeReport
	{
		bool haveProjection = false;
		float proj[4] = { 0.0f, 0.0f, 0.0f, 0.0f };
		int maskTrianglesStandard = 0;
		int maskTrianglesInverse = 0;
		bool haveEyeToHead = false;
		float offsetX = 0.0f;
		float offsetY = 0.0f;
		float offsetZ = 0.0f;
		float cantDegrees = 0.0f;
	};

	struct BackendReport
	{
		std::string name = "unknown";
		bool detected = false;
		bool requested = false;
		bool hosting = false;
		std::string statusText;
		std::string declineReason;
	};

	struct RenderPathReport
	{
		bool disabled = false;
		std::string reason;
		bool d3dReady = false;
	};

	struct PlacementReport
	{
		std::string attachMode = "unknown";
		std::string positioningMethod = "unknown";
		float offsetX = 0.0f;
		float offsetY = 0.0f;
		float offsetZ = 0.0f;
		bool offsetClamped = false;
	};

	struct PanelReport
	{
		bool haveTexture = false;
		unsigned int width = 0;
		unsigned int height = 0;
		std::string format = "unknown";
		unsigned int sampleCount = 1;
		bool copyCompatible = true;
		std::string copyReason;
		std::string focusedClient = "(none)";
	};

	struct SafeAreaReport
	{
		bool valid = false;
		bool usedHiddenAreaMesh = false;
		float safeAreaFractionOfRaw = 0.0f;
		float safeTangents[4] = { 0.0f, 0.0f, 0.0f, 0.0f };
		bool fitEnabled = true;
	};

	struct ReportInput
	{
		std::string helperVersion = "unknown";
		std::string timestamp;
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

		std::vector<std::string> extraLines;
	};

	namespace detail
	{
		constexpr float kRadToDeg = 57.2957795f;

		inline float Safe(float v)
		{
			return std::isfinite(v) ? v : 0.0f;
		}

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

	inline std::string BundleFileName(const std::string& stamp)
	{
		return "ImGuiVRHelper-diagnostics-" +
		       (stamp.empty() ? std::string("unknown-time") : stamp) + ".txt";
	}

	inline std::string FormatReport(const ReportInput& in)
	{
		using namespace detail;

		std::string out;
		out.reserve(4096);

		out += "ImGuiVRHelper diagnostics report\n";
		out += "================================\n";
		out += Line("Helper version: %s", in.helperVersion.empty() ? "unknown" : in.helperVersion.c_str());
		if (!in.timestamp.empty())
			out += Line("Generated: %s", in.timestamp.c_str());
		out += "\n";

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

			if (eye.maskTrianglesStandard == 0 && eye.maskTrianglesInverse == 0)
				out += Verdict("no lens mask reported for this eye; HUD fitting uses the raw frustum");
		}
		out += "\n";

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

		if (in.backend.hosting)
			out += Verdict(
				"menus are a NATIVE compositor layer; if invisible, the layer is submitted "
				"but not composited/placed (see PLACEMENT)");
		else if (in.backend.requested)
			out += Verdict("menus are drawn IN-SCENE (the fallback, not a failure)");
		out += "\n";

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

		out += "PLACEMENT\n";
		out += Line("Attach mode: %s", in.placement.attachMode.empty() ? "unknown" : in.placement.attachMode.c_str());
		out += Line("Positioning: %s", in.placement.positioningMethod.empty() ? "unknown" : in.placement.positioningMethod.c_str());
		out += Line("Stored offset from head: (%.3f, %.3f, %.3f) m",
			Safe(in.placement.offsetX), Safe(in.placement.offsetY), Safe(in.placement.offsetZ));
		if (in.placement.offsetClamped)
			out += Verdict("the stored offset was outside the sane range and has been clamped");

		if (std::isfinite(in.placement.offsetZ) && in.placement.offsetZ >= 0.0f)
			out += Verdict("panel sits BEHIND the head (+Z); it will not be visible in front of you");
		else if (std::isfinite(in.placement.offsetZ) && in.placement.offsetZ > -0.25f)
			out += Verdict("panel is very close (<25 cm); most lenses cannot focus that near");
		if (std::isfinite(in.placement.offsetY) && std::fabs(in.placement.offsetY) > 1.0f)
			out += Verdict("panel is more than a metre above/below eye level");
		out += "\n";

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
