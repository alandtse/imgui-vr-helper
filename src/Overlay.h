// SPDX-License-Identifier: GPL-3.0-or-later WITH LicenseRef-Modding-Exception
// Copyright (c) 2025 ImGuiVRHelper contributors. See COPYING and EXCEPTIONS.md.
//
// Overlay subsystem state: positioning settings, attach modes, wand-laser
// intersection state, and the fixed-world transform fallback.
//
// This is the helper-side replacement for the overlay-related portions of
// Community Shaders' VR class (settings.VRMenu*, wandState,
// fixedWorldOverlayPosition, Config::*). Overlay submission, drag, and the
// in-scene fallback all consume State::GetSingleton().

#pragma once

#include <atomic>

#include <SimpleMath.h>
#include <imgui.h>
#include <openvr.h>

#include "ImGuiVRHelperInput.h"  // InputDeviceType
#include "internal/DiagnosticsKey.h"
#include "internal/OverlayPlacement.h"

namespace ImGuiVRHelper::Overlay
{
	using DirectX::SimpleMath::Matrix;
	using DirectX::SimpleMath::Vector3;
	using ImGuiVRHelperPluginAPI::InputDeviceType;

	// ---- Constants ------------------------------------------------------

	namespace Config
	{
		inline constexpr int kOverlayWidth = 1920;
		inline constexpr int kOverlayHeight = 1080;
		inline constexpr float kOverlayAspect = static_cast<float>(kOverlayHeight) / static_cast<float>(kOverlayWidth);

		// Default supersample for view-filling panels (see Settings::hudSupersample).
		// A HUD layer fills most of the FOV (see hudCoverage), so a 1x texture
		// stretched that wide reads as pixelated; 2x keeps text sharp. Clients learn
		// the real panel size from GetPanel and scale their framebuffer to match
		// (see StatusHUD's DisplayFramebufferScale).
		inline constexpr int kHUDSupersample = 2;
		inline constexpr int kMaxHUDSupersample = 3;  // VRAM ceiling; clamps the setting

		inline constexpr float kDefaultMenuScale = 1.0f;
		inline constexpr float kMinMenuScale = 0.1f;
		inline constexpr float kMaxMenuScale = 5.0f;

		// Poke (direct-touch) interaction. In front of kPokeShellMeters of the
		// panel plane (one-sided -- ANY depth past the plane stays in poke mode,
		// no far boundary, so pushing all the way through can't flicker back to
		// the laser's ray-t<0 dead zone), WandPointing projects a tip point
		// straight onto the plane instead of casting a ray. 12cm is wider than
		// the click engage/release band below purely so the shell's near
		// boundary itself doesn't sit inside a single frame's hand-speed travel
		// (a hand crossing at ~2 m/s covers ~2cm/frame at 90Hz) -- a thin shell
		// can miss the transition on entry.
		inline constexpr float kPokeShellMeters = 0.12f;
		// Forward offset (meters, along the controller's own forward axis) from
		// the OpenVR tracked origin to the point poke tests against. The tracked
		// reference point sits well back from where a controller visually looks
		// touched (grip/sensor ring, not the tip) -- confirmed live: without
		// this, poke only engaged once the WHOLE controller had passed through
		// the panel, not when its tip first touched. Approximate; varies by
		// controller model (Vive wands are longer than Index/Touch), so this is
		// a single compromise default, not a measured constant.
		inline constexpr float kPokeTipOffsetMeters = 0.08f;
		// Click hysteresis: engage when the controller crosses 5mm PAST the
		// plane, release only once it backs out to 20mm in FRONT of it. The
		// wide, asymmetric band (engage near the plane, release well clear of
		// it) is what keeps a hand hovering at contact depth from chattering --
		// a tight symmetric band re-triggers on tremor alone.
		inline constexpr float kPokeEngageDepthMeters = -0.005f;
		inline constexpr float kPokeReleaseDepthMeters = 0.020f;

		inline constexpr float kMinGlobalHUDDepthMetres = Placement::kMinGlobalHUDDepthMetres;

		// Fraction of each eye's view the HUD quad covers (see hudCoverage). Min/max
		// are shared by the settings slider and the render-time clamp so the two
		// can't disagree.
		inline constexpr float kDefaultHUDCoverage = Placement::kDefaultHUDCoverage;
		inline constexpr float kMinHUDCoverage = Placement::kMinHUDCoverage;
		inline constexpr float kMaxHUDCoverage = Placement::kMaxHUDCoverage;

		// HMD-relative defaults (meters). Defined in the pure placement module so
		// the untouched-offset rule and its unit tests use the same numbers.
		inline constexpr float kDefaultHMDOffsetX = Placement::kDefaultHMDOffsetX;
		inline constexpr float kDefaultHMDOffsetY = Placement::kDefaultHMDOffsetY;
		inline constexpr float kDefaultHMDOffsetZ = Placement::kDefaultHMDOffsetZ;

		// Controller-relative defaults (meters).
		inline constexpr float kDefaultControllerOffsetX = 0.295f;
		inline constexpr float kDefaultControllerOffsetY = 0.211f;
		inline constexpr float kDefaultControllerOffsetZ = 0.063f;

		/// Scale matrix matching the overlay's aspect ratio. Y is scaled
		/// proportionally so the overlay stays visually square.
		inline Matrix CreateScaleMatrix(float scale)
		{
			return Matrix::CreateScale(scale, scale * kOverlayAspect, scale);
		}
	}

	// ---- Enums ----------------------------------------------------------

	enum class AttachMode
	{
		HMDOnly = 0,
		ControllerOnly = 1,
		Both = 2,
		None = 3,
	};

	enum class PositioningMethod
	{
		HMDRelative = 0,
		FixedWorld = 1,
	};

	enum class OverlayType
	{
		HMD,
		Controller,
	};

	/// Whether attachMode still renders an anchor of this type. Shared by every
	/// consumer of a previously-resolved OverlayType (a wand hit, a cached drag
	/// mode) so "is this anchor still live" has one definition instead of each
	/// call site re-deriving it and risking drift.
	constexpr bool IsAttachModeCompatible(OverlayType type, AttachMode attachMode)
	{
		return type == OverlayType::HMD ? (attachMode == AttachMode::HMDOnly || attachMode == AttachMode::Both) :
		                                  (attachMode == AttachMode::ControllerOnly || attachMode == AttachMode::Both);
	}

	/// Style of the helper-composited wand pointer (drawn for every focused
	/// client that doesn't set kClientFlag_OwnCursor). Both anchor their hotspot
	/// at the exact wand hit; this is a presentation choice.
	enum class CursorStyle
	{
		Dot = 0,    ///< Filled disc with a dark outline (legible at distance).
		Arrow = 1,  ///< Classic desktop arrow, tip at the hit point.
	};

	// ---- Settings -------------------------------------------------------

	struct Settings
	{
		float menuScale = Config::kDefaultMenuScale;
		PositioningMethod positioningMethod = PositioningMethod::FixedWorld;
		AttachMode attachMode = AttachMode::HMDOnly;
		InputDeviceType attachController = InputDeviceType::Secondary;

		// HMD-relative offsets.
		float hmdOffsetX = Config::kDefaultHMDOffsetX;
		float hmdOffsetY = Config::kDefaultHMDOffsetY;
		float hmdOffsetZ = Config::kDefaultHMDOffsetZ;

		// Controller-relative offsets.
		float controllerOffsetX = Config::kDefaultControllerOffsetX;
		float controllerOffsetY = Config::kDefaultControllerOffsetY;
		float controllerOffsetZ = Config::kDefaultControllerOffsetZ;

		bool enableWandPointing = true;

		/// Style of the helper-composited wand pointer. Applies to every focused
		/// client that takes the default (helper-drawn) pointer.
		CursorStyle cursorStyle = CursorStyle::Dot;

		/// Scale multiplier on the helper-drawn pointer's on-panel size (1.0 =
		/// the built-in default). Accessibility knob: larger/smaller for
		/// visibility or precision-aiming preference.
		float cursorSize = 1.0f;

		/// RGBA tint applied to the helper-drawn pointer's fill color (its dark
		/// outline stays dark for contrast against any panel content). Alpha
		/// scales the baked per-pixel coverage, not a flat overlay.
		float cursorColor[4] = { 1.0f, 1.0f, 1.0f, 1.0f };

		/// Route-on-press input leases (see internal/InputLeases.h). Kill-switch
		/// only — false reverts to the legacy settle-latch + suppression-flag
		/// routing in case a regression surfaces in the field. Not in the UI.
		bool useInputLeases = true;

		// Drag-to-reposition. On by default so the documented grip-to-move gesture
		// works out of the box; gated to off-panel grip so it can't hijack on-panel
		// menu input.
		bool enableDragToReposition = true;
		float autoResetDistance = 1000.0f;  ///< game units; 0 disables auto-reset

		/// When true, an overlay may only be OPENED while the game is paused
		/// (RE::UI::GameIsPaused()), so menus never affect live gameplay —
		/// matching Community Shaders' original pause-only menu. Switching
		/// between already-open overlays and closing are always allowed.
		bool onlyOpenWhilePaused = true;

		/// Show a one-time welcome banner on the HUD at startup (how to open
		/// overlays). Auto-dismisses after ~30s or when you enter the game.
		bool showWelcome = true;

		/// Controller combos the helper owns for opening / closing the active
		/// overlay. Open focuses the last-opened overlay (or the first mod
		/// overlay on a cold start); close releases focus. Defaults match
		/// Community Shaders' original VR menu binds so muscle memory carries
		/// over. Rebindable from the controller map; persisted as packed values.
		/// OpenVR key codes: X/A = 7, B/Y = 1, grip = 2.
		std::vector<ImGuiVRHelperPluginAPI::InputCombo> openMenuKeys = {
			ImGuiVRHelperPluginAPI::InputCombo::Secondary(7),
			ImGuiVRHelperPluginAPI::InputCombo::Secondary(1),
		};
		std::vector<ImGuiVRHelperPluginAPI::InputCombo> closeMenuKeys = {
			ImGuiVRHelperPluginAPI::InputCombo::Both(2),
		};

		/// Preferred order of mod overlays (by client name) for the overlay cycle
		/// and the open combo's "first mod" pick (top = opened first). Clients not
		/// listed fall to the end in registration order. Empty = registration
		/// order. Set from the helper's "Overlay order" UI.
		std::vector<std::string> overlayOrder;

		// Thumbstick deadzone (also used for drag-depth control). Bumped
		// from 0.1 to 0.2 — most VR controllers have hardware drift in
		// the 0.05-0.15 range, and 0.1 left the cursor noticeably
		// drifting after stick release. SteamVR's own input deadzone
		// defaults are also in the 0.2 ballpark.
		float mouseDeadzone = 0.2f;

		/// RGBA color blended into the overlay while it's being dragged.
		/// Default: yellow at 30% alpha, matching SCS's visual feedback.
		float dragHighlightColor[4] = { 1.0f, 1.0f, 0.0f, 0.3f };

		/// Spdlog level name: "trace", "debug", "info", "warn", "err",
		/// "critical", "off". Applied at plugin load. Default "info".
		std::string logLevel = "info";

		/// Smoke test for kClientFlag_HUDMode. When on, the helper
		/// registers a synthetic HUD-mode client and renders a
		/// calibration grid into its panel RTV every frame. Toggle
		/// off to clear. Lives in the Diagnostics section of the
		/// settings UI; default off.
		bool showHUDDemo = false;

		/// Distance (meters) from the HMD to the HUD-mode plane. All
		/// kClientFlag_HUDMode clients render onto a flat quad at this
		/// depth in front of the user. Closer values feel like a
		/// "thin glass layer" / monitor stuck to the headset; farther
		/// values feel like a billboard floating in space. 0.5 is
		/// roughly the minimum comfortable focal distance on most VR
		/// lenses; pushing closer than that strains the eyes.
		float hudDepth = 1.0f;

		/// Fraction of each eye's view frustum the HUD plane fills, at
		/// hudDepth. The helper derives the quad's extents (and off-center
		/// position, since HMD frustums are asymmetric) directly from the
		/// per-eye projection tangents, so the HUD covers the actual view
		/// like a screen rather than a small fixed-FOV window. 1.0 = edge
		/// to edge (may clip at the lens mask on some HMDs); smaller values
		/// shrink it toward a comfortable window. Clamped to
		/// [kMinHUDCoverage, kMaxHUDCoverage].
		float hudCoverage = Config::kDefaultHUDCoverage;

		/// Opt-in world depth/stencil stamping behind opaque HUD pixels (alpha 254+).
		bool hudDepthOcclusion = false;

		/// Base resolution of every overlay panel texture, before HUD
		/// supersampling. Higher = sharper but more VRAM; pick to suit the
		/// headset/monitor. Common presets are offered in the settings UI
		/// (1920x1080 / 2560x1440 / 3840x2160). Applied when panels allocate,
		/// so a change takes effect on restart. Defaults to kOverlayWidth/Height.
		int baseWidth = Config::kOverlayWidth;
		int baseHeight = Config::kOverlayHeight;

		/// Supersample multiplier for panels that fill the view: HUD layers, the
		/// settings panel and the toasts/welcome. Their texture is
		/// baseWidth*hudSupersample wide so wide-FOV content stays crisp instead
		/// of pixelated. 1 = off. Clamped to [1, 3]. Applied at allocation
		/// (restart). Defaults to kHUDSupersample.
		int hudSupersample = Config::kHUDSupersample;

		/// Vertical placement of the toasts/welcome banner, as a fraction of the
		/// panel height (0 = top edge, 1 = bottom). The banner is pivoted by its
		/// top-center. Clamped to [0, 1]. Default 0.18 (near the top).
		float toastTopFraction = 0.18f;

		/// Host the focused menu as a native runtime overlay layer instead of drawing
		/// it into the eye buffers. Falls back to in-scene rendering whenever the
		/// runtime cannot host it; toggling off and on retries.
		bool useRuntimeOverlay = false;

		/// Fit HUD-mode quads inside the headset's binocular unmasked frustum
		/// computed from GetProjectionRaw + GetHiddenAreaMesh. Keeps HUD edges
		/// (like top-left banners/menus) off the lens mask across HMDs.
		bool hudFitSafeArea = true;

		/// Virtual-key code that writes the remote-diagnostics bundle (default
		/// F8). Must work when nothing is rendered at all, so it is polled from the
		/// input hook rather than from any UI (see PollDiagnosticHotkey in
		/// Hooks.cpp). 0 disables the hotkey.
		///
		/// Chosen by auditing three sources, in increasing order of how easy they
		/// are to miss: mod config files, ENB/ReShade Key*=N values, and plugin DLL
		/// strings. Two earlier picks were wrong and are recorded here so the
		/// reasoning is not repeated: F10 looked free but is Open Shaders'
		/// Menu.OverlayToggleKey (VK 121) in this install, and F7 looked free but
		/// the game's own control map carries it plus F4/F5/F6/F12 with real debug
		/// overlay actions. F8 survives all three: no config value, no Key*=N, no
		/// DLL string, and the control map lists it only as a bare event with no
		/// action bound.
		///
		/// Still avoid: F1 (SKSE Menu Framework), F10 (Open Shaders), F4/F5/F6/F12
		/// (game debug overlay actions). The audit table and the reason each key is
		/// excluded live in src/internal/DiagnosticsKey.h; the test suite fails if
		/// this default ever collides with an entry there.
		int diagnosticBundleVK = DiagnosticsKey::kDefaultBundleVK;
		/// Modifier held with diagnosticBundleVK (default VK_SHIFT), matching the
		/// helper's existing Shift+F4 menu toggle. 0 requires the bare key; set it
		/// to VK_CONTROL (0x11) or VK_MENU (0x12) to move the chord.
		int diagnosticBundleModifierVK = DiagnosticsKey::kDefaultBundleModifierVK;
	};

	// ---- Runtime state --------------------------------------------------

	struct WandState
	{
		// Written on the render thread by WandPointing::ComputeIntersection;
		// also read from devbench's listener thread (DiagnosticsJson).
		std::atomic<bool> isIntersecting = false;
		std::atomic<float> uvCoordinatesX = 0.0f;
		std::atomic<float> uvCoordinatesY = 0.0f;
		// Signed perpendicular distance from the pointing controller to the
		// matched panel's plane, in meters (negative = past the plane). Only
		// meaningful when isIntersecting; consumed by HelperImpl::UpdatePokeContact's
		// poke-click hysteresis (see Config::kPokeEngage/ReleaseDepth), called
		// from DispatchFrame on the render thread.
		std::atomic<float> depthMeters = 0.0f;
		vr::TrackedDeviceIndex_t controllerIndex = vr::k_unTrackedDeviceIndexInvalid;
		Vector3 rayOrigin = Vector3::Zero;
		Vector3 rayDirection = Vector3::Zero;
		// Which overlay anchor (HMD- or controller-attached) the hit above belongs to, for
		// AttachMode::Both where the panel is drawn at both locations at once. Set alongside
		// isIntersecting/uvCoordinates by WandPointing::ComputeIntersection. Consumed by
		// InSceneOverlay's cursor-marker pass to draw the marker at the same anchor the panel
		// quad it's landing on uses.
		OverlayType matchedOverlayType = OverlayType::HMD;
	};

	struct FixedWorldPosition
	{
		Matrix m = Matrix::Identity;
		bool initialized = false;
	};

	struct DragState
	{
		std::atomic<bool> dragging = false;
		vr::TrackedDeviceIndex_t controllerIndex = vr::k_unTrackedDeviceIndexInvalid;
		bool isPrimary = false;
		bool isSecondary = false;
		Matrix initialControllerMatrix = Matrix::Identity;
		Matrix initialOverlayMatrix = Matrix::Identity;
		Matrix startControllerMatrix = Matrix::Identity;
		/// Invert(initialControllerMatrix), cached at grip-press (FixedWorld mode's
		/// rigid-attach recompute needs it every frame; it's constant for the drag).
		Matrix initialControllerMatrixInverse = Matrix::Identity;

		enum class Mode
		{
			None,
			FixedWorld,
			HMD,
			Controller,
		} mode = Mode::None;

		Vector3 initialHMDOffset = Vector3::Zero;
		Vector3 initialControllerOffset = Vector3::Zero;
		float initialHMDScale = 1.0f;

		/// True for a drag started via HelperImpl::RequestReposition (a client's own on-panel
		/// "Move" affordance, held with trigger) rather than the off-panel grip gesture. Changes
		/// how UpdateActiveDrag decides to end the drag: State::repositionRequested each frame
		/// instead of the grip button, since the client — not raw grip state — owns the "still
		/// held" signal here (grip itself may be bound to something else by the underlying game
		/// while that client's menu is up, e.g. Skyrim's dialogue menu closes on grip).
		std::atomic<bool> clientRequested = false;
	};

	// ---- Singleton ------------------------------------------------------

	/// Clamp `s.hmdOffset{X,Y,Z}` to valid in-front bounds (see
	/// internal/OverlayPlacement.h). Returns true if any offset changed.
	bool ClampHMDOffsets(Settings& s);

	/// Persist Settings to Data/SKSE/Plugins/ImGuiVRHelper.toml. Safe to
	/// call any time after Globals::IsReady().
	void SaveSettings();

	/// Load Settings from Data/SKSE/Plugins/ImGuiVRHelper.toml if it
	/// exists. Missing fields fall back to defaults; corrupt files log a
	/// warning and leave defaults intact. If a legacy .json from a prior
	/// helper version is present, its values are migrated and the .json
	/// is removed on the way through.
	void LoadSettings();

	/// If the TOML config file doesn't exist on disk, write the current
	/// (default) Settings to it so the user has a discoverable file to
	/// edit. Idempotent — silent if the file is already present.
	void WriteDefaultsIfMissing();

	/// Apply Settings::logLevel to spdlog's default logger. Safe to call
	/// after SKSE::Init has set up logging.
	void ApplyLogLevel();

	class State
	{
	public:
		static State& GetSingleton();

		Settings settings;
		WandState wandState;
		FixedWorldPosition fixedWorld;
		DragState dragState;

		bool lastKnownLeftHandedMode = false;
		bool overlayVisible = false;  ///< populated by HelperImpl::IsOverlayVisible
		bool hasCustomHMDOffsets = false;
		bool checkedHMDSafeAreaStartup = false;

		/// Set by HelperImpl::RequestReposition when the focused client calls it this frame (its
		/// own on-panel "Move" affordance, held with trigger); consumed (and reset false) by
		/// OverlayDrag::Update each DispatchFrame. The client must call it again every frame it
		/// wants the drag to continue -- a heartbeat, not a toggle -- so simply not calling it
		/// (trigger released) ends the drag on the next Update.
		bool repositionRequested = false;

		/// World position the player was at when fixed-world overlay last
		/// snapped. Used by auto-reset distance check.
		RE::NiPoint3 savedPlayerWorldPos{};

		/// Per-controller polled state, populated by Input.cpp once that
		/// port lands. Until then, all isPressed/thumbsticks read 0.
		RE::VRControllerState primaryControllerState{};
		RE::VRControllerState secondaryControllerState{};

		/// Synthetic wand-pointer override (devbench bridge): while active, the
		/// input-thread wand updates force the hit to (u,v) on the panel, so an
		/// agent can drive deterministic clicks without a headset. Atomics:
		/// written from devbench's listener thread, read on the input thread.
		struct DebugPointerOverride
		{
			std::atomic<bool> active{ false };
			std::atomic<float> u{ 0.5f };
			std::atomic<float> v{ 0.5f };
		};
		DebugPointerOverride debugPointer;

	private:
		State() = default;
	};
}
