// SPDX-License-Identifier: GPL-3.0-or-later WITH LicenseRef-Modding-Exception
// Copyright (c) 2025 ImGuiVRHelper contributors. See COPYING and EXCEPTIONS.md.
//
// Pure HMD visible-area / lens-mask geometry. Zero CommonLibVR, Windows, or
// OpenVR runtime dependency so headless unit tests exercise the exact math.

#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <vector>

namespace ImGuiVRHelper::Util
{
	struct Point2D
	{
		float x = 0.0f;
		float y = 0.0f;
	};

	/// Tangents (`x / -z` and `y / -z`) describing an axis-aligned frustum in head space.
	struct HMDRectTangents
	{
		float left = 0.0f;
		float right = 0.0f;
		float bottom = 0.0f;
		float top = 0.0f;

		[[nodiscard]] bool IsValid() const noexcept
		{
			return std::isfinite(left) && std::isfinite(right) &&
			       std::isfinite(bottom) && std::isfinite(top) &&
			       right > left && top > bottom;
		}

		[[nodiscard]] float Width() const noexcept { return right - left; }
		[[nodiscard]] float Height() const noexcept { return top - bottom; }
		[[nodiscard]] float CenterX() const noexcept { return 0.5f * (left + right); }
		[[nodiscard]] float CenterY() const noexcept { return 0.5f * (bottom + top); }
		[[nodiscard]] float Area() const noexcept { return IsValid() ? Width() * Height() : 0.0f; }
	};

	/// One eye's OpenVR projection, transform, and lens-mask meshes.
	struct HMDEyeGeometry
	{
		float proj[4]{};  ///< Raw tangents {left, right, bottom, top} in eye space
		float eyeToHead[3][4]{
			{ 1.0f, 0.0f, 0.0f, 0.0f },
			{ 0.0f, 1.0f, 0.0f, 0.0f },
			{ 0.0f, 0.0f, 1.0f, 0.0f }
		};                                 ///< OpenVR HmdMatrix34_t layout (eye -> head)
		std::vector<Point2D> hiddenTris;   ///< k_eHiddenAreaMesh_Standard triangles in [0,1]^2
		std::vector<Point2D> inverseTris;  ///< k_eHiddenAreaMesh_Inverse triangles in [0,1]^2
	};

	struct HMDSafeAreaResult
	{
		bool valid = false;
		bool usedHiddenAreaMesh = false;
		HMDRectTangents safeTangents{};       ///< Largest binocular unmasked rectangle in head space
		HMDRectTangents rawUnionTangents{};   ///< Enclosing rectangle of both eyes' raw frustums in head space
		HMDRectTangents perEyeUnmasked[2]{};  ///< Per-eye unmasked bounding tangents in head space
		float eyeCantDeg[2]{};                ///< Horizontal eye azimuth relative to head -Z (deg, +right/-left)
		float safeAreaFractionOfRaw = 0.0f;   ///< safeTangents.Area() / rawUnionTangents.Area()
		// Safe rectangle bounds normalized inside rawUnionTangents in screen/ImGui [0,1]^2
		// where (0,0) is top-left and (1,1) is bottom-right.
		float rawUvMinX = 0.0f;
		float rawUvMaxX = 1.0f;
		float rawUvMinY = 0.0f;
		float rawUvMaxY = 1.0f;
	};

	namespace detail
	{
		inline bool HasValidRotation(const float m[3][4]) noexcept
		{
			for (int r = 0; r < 3; ++r) {
				const float lenSq = m[r][0] * m[r][0] + m[r][1] * m[r][1] + m[r][2] * m[r][2];
				if (!std::isfinite(lenSq) || lenSq < 1e-4f)
					return false;
			}
			for (int r = 0; r < 3; ++r) {
				if (!std::isfinite(m[r][3]))
					return false;
			}
			return true;
		}

		inline void GetCleanEyeToHead(const HMDEyeGeometry& eye, float out[3][4]) noexcept
		{
			if (HasValidRotation(eye.eyeToHead)) {
				for (int r = 0; r < 3; ++r)
					for (int c = 0; c < 4; ++c)
						out[r][c] = eye.eyeToHead[r][c];
				return;
			}
			for (int r = 0; r < 3; ++r)
				for (int c = 0; c < 4; ++c)
					out[r][c] = (r == c) ? 1.0f : 0.0f;
		}

		inline bool HasValidProj(const float proj[4]) noexcept
		{
			return std::isfinite(proj[0]) && std::isfinite(proj[1]) &&
			       std::isfinite(proj[2]) && std::isfinite(proj[3]) &&
			       proj[1] > proj[0] && proj[3] > proj[2];
		}

		/// Invert a 3x4 affine eyeToHead matrix assuming rigid/linear rotation+translation.
		inline bool TransformHeadPointToEye(float headX, float headY, float headZ,
			const float m[3][4], float& outX, float& outY, float& outZ) noexcept
		{
			// Invert upper 3x3 explicitly so even slight scaling or non-orthogonality
			// transforms cleanly without assuming strict unit-norm basis vectors.
			const float a00 = m[0][0], a01 = m[0][1], a02 = m[0][2];
			const float a10 = m[1][0], a11 = m[1][1], a12 = m[1][2];
			const float a20 = m[2][0], a21 = m[2][1], a22 = m[2][2];

			const float c00 = a11 * a22 - a12 * a21;
			const float c01 = a12 * a20 - a10 * a22;
			const float c02 = a10 * a21 - a11 * a20;
			const float det = a00 * c00 + a01 * c01 + a02 * c02;
			if (!std::isfinite(det) || std::abs(det) < 1e-6f)
				return false;

			const float invDet = 1.0f / det;
			const float dx = headX - m[0][3];
			const float dy = headY - m[1][3];
			const float dz = headZ - m[2][3];

			const float c10 = a02 * a21 - a01 * a22;
			const float c11 = a00 * a22 - a02 * a20;
			const float c12 = a01 * a20 - a00 * a21;
			const float c20 = a01 * a12 - a02 * a11;
			const float c21 = a02 * a10 - a00 * a12;
			const float c22 = a00 * a11 - a01 * a10;

			outX = (c00 * dx + c10 * dy + c20 * dz) * invDet;
			outY = (c01 * dx + c11 * dy + c21 * dz) * invDet;
			outZ = (c02 * dx + c12 * dy + c22 * dz) * invDet;
			return true;
		}
	}  // namespace detail

	/// Winding-order-agnostic 2D point-in-triangle check (openvr.h warns that
	/// HiddenAreaMesh winding can vary per HMD and per eye).
	inline bool PointInTriangle2D(float px, float py,
		const Point2D& a, const Point2D& b, const Point2D& c) noexcept
	{
		const auto cross = [](float ax, float ay, float bx, float by, float cx, float cy) noexcept {
			return (bx - ax) * (cy - ay) - (by - ay) * (cx - ax);
		};
		const float d1 = cross(px, py, a.x, a.y, b.x, b.y);
		const float d2 = cross(px, py, b.x, b.y, c.x, c.y);
		const float d3 = cross(px, py, c.x, c.y, a.x, a.y);

		// Ignore degenerate zero-area triangles so line artifacts can't mask interior points.
		const float triArea2 = std::abs(cross(a.x, a.y, b.x, b.y, c.x, c.y));
		if (triArea2 <= 1e-10f)
			return false;

		constexpr float kEps = -1e-6f;
		const bool allNonNeg = (d1 >= kEps) && (d2 >= kEps) && (d3 >= kEps);
		const bool allNonPos = (d1 <= -kEps) && (d2 <= -kEps) && (d3 <= -kEps);
		return allNonNeg || allNonPos;
	}

	/// Test normalized eye-viewport coordinates (u in [0,1] left->right, v in [0,1]
	/// bottom->top per OpenVR GetHiddenAreaMesh NDC semantics) against one eye's masks.
	inline bool IsNormalizedEyePointVisible(float u, float v,
		const std::vector<Point2D>& hiddenTris,
		const std::vector<Point2D>& inverseTris) noexcept
	{
		if (!std::isfinite(u) || !std::isfinite(v) || u < 0.0f || u > 1.0f || v < 0.0f || v > 1.0f)
			return false;

		const std::size_t hiddenCount = hiddenTris.size() - (hiddenTris.size() % 3);
		if (hiddenCount >= 3) {
			for (std::size_t i = 0; i < hiddenCount; i += 3) {
				if (PointInTriangle2D(u, v, hiddenTris[i], hiddenTris[i + 1], hiddenTris[i + 2]))
					return false;
			}
			return true;
		}

		const std::size_t invCount = inverseTris.size() - (inverseTris.size() % 3);
		if (invCount >= 3) {
			for (std::size_t i = 0; i < invCount; i += 3) {
				if (PointInTriangle2D(u, v, inverseTris[i], inverseTris[i + 1], inverseTris[i + 2]))
					return true;
			}
			return false;
		}

		return true;
	}

	/// Test whether a head-space 3D point `(headX, headY, headZ)` falls inside
	/// `eye`'s unmasked viewing frustum.
	inline bool IsHeadPointVisibleInEye(float headX, float headY, float headZ,
		const HMDEyeGeometry& eye, bool& outInRawFrustum) noexcept
	{
		outInRawFrustum = false;
		if (!detail::HasValidProj(eye.proj))
			return false;

		float m[3][4]{};
		detail::GetCleanEyeToHead(eye, m);
		float ex = 0.0f, ey = 0.0f, ez = 0.0f;
		if (!detail::TransformHeadPointToEye(headX, headY, headZ, m, ex, ey, ez) || ez >= -1e-4f)
			return false;

		const float tx = ex / (-ez);
		const float ty = ey / (-ez);
		const float u = (tx - eye.proj[0]) / (eye.proj[1] - eye.proj[0]);
		const float v = (ty - eye.proj[2]) / (eye.proj[3] - eye.proj[2]);
		if (!std::isfinite(u) || !std::isfinite(v) || u < 0.0f || u > 1.0f || v < 0.0f || v > 1.0f)
			return false;

		outInRawFrustum = true;
		return IsNormalizedEyePointVisible(u, v, eye.hiddenTris, eye.inverseTris);
	}

	inline bool IsHeadPointVisibleInEye(float headX, float headY, float headZ,
		const HMDEyeGeometry& eye) noexcept
	{
		bool unused = false;
		return IsHeadPointVisibleInEye(headX, headY, headZ, eye, unused);
	}

	/// Project a normalized OpenVR hidden-area point `(u, v)` from eye space onto
	/// the head-space tangent plane (`x_head / -z_head`, `y_head / -z_head`) at `depth`.
	inline bool ProjectNormalizedEyePointToHeadTangents(float u, float v,
		const HMDEyeGeometry& eye, float depth, Point2D& outTangents) noexcept
	{
		if (!detail::HasValidProj(eye.proj) || depth <= 1e-4f)
			return false;

		float m[3][4]{};
		detail::GetCleanEyeToHead(eye, m);

		const float tx = eye.proj[0] + u * (eye.proj[1] - eye.proj[0]);
		const float ty = eye.proj[2] + v * (eye.proj[3] - eye.proj[2]);

		// Direction of ray (tx, ty, -1) in head space.
		const float dx = m[0][0] * tx + m[0][1] * ty - m[0][2];
		const float dy = m[1][0] * tx + m[1][1] * ty - m[1][2];
		const float dz = m[2][0] * tx + m[2][1] * ty - m[2][2];
		if (dz >= -1e-4f)
			return false;

		const float s = (-depth - m[2][3]) / dz;
		if (!(s > 0.0f) || !std::isfinite(s))
			return false;

		const float hx = m[0][3] + s * dx;
		const float hy = m[1][3] + s * dy;
		outTangents = { hx / depth, hy / depth };
		return std::isfinite(outTangents.x) && std::isfinite(outTangents.y);
	}

	/// Compute horizontal yaw cant angle (degrees) of the eye optical axis (`-Z_eye`)
	/// projected onto the head XZ plane (`atan2(forwardX, -forwardZ)`).
	inline float ComputeEyeCantDeg(const HMDEyeGeometry& eye) noexcept
	{
		float m[3][4]{};
		detail::GetCleanEyeToHead(eye, m);
		const float fwdX = -m[0][2];
		const float fwdZ = -m[2][2];
		constexpr float kRadToDeg = 57.2957795f;
		return std::atan2(fwdX, -fwdZ) * kRadToDeg;
	}

	/// Compute the largest binocular unmasked head-space rectangle at `referenceDepth`,
	/// along with raw union bounds and per-eye unmasked bounds.
	inline HMDSafeAreaResult ComputeSafeArea(const HMDEyeGeometry& eyeL, const HMDEyeGeometry& eyeR,
		float referenceDepth = 1.0f, int gridSize = 128)
	{
		HMDSafeAreaResult result;
		if (!detail::HasValidProj(eyeL.proj) || !detail::HasValidProj(eyeR.proj))
			return result;

		const float depth = (std::isfinite(referenceDepth) && referenceDepth >= 0.1f) ? referenceDepth : 1.0f;
		const int n = std::clamp(gridSize, 16, 256);

		result.eyeCantDeg[0] = ComputeEyeCantDeg(eyeL);
		result.eyeCantDeg[1] = ComputeEyeCantDeg(eyeR);
		result.usedHiddenAreaMesh =
			(eyeL.hiddenTris.size() >= 3 || eyeR.hiddenTris.size() >= 3 ||
				eyeL.inverseTris.size() >= 3 || eyeR.inverseTris.size() >= 3);

		// Start bounding box from the projected raw corners of both eyes.
		float minTanX = std::numeric_limits<float>::infinity();
		float maxTanX = -std::numeric_limits<float>::infinity();
		float minTanY = std::numeric_limits<float>::infinity();
		float maxTanY = -std::numeric_limits<float>::infinity();
		const HMDEyeGeometry* eyes[2] = { &eyeL, &eyeR };
		for (int e = 0; e < 2; ++e) {
			for (int iu = 0; iu <= 1; ++iu) {
				for (int iv = 0; iv <= 1; ++iv) {
					Point2D pt{};
					if (ProjectNormalizedEyePointToHeadTangents(
							static_cast<float>(iu), static_cast<float>(iv), *eyes[e], depth, pt)) {
						minTanX = std::min(minTanX, pt.x);
						maxTanX = std::max(maxTanX, pt.x);
						minTanY = std::min(minTanY, pt.y);
						maxTanY = std::max(maxTanY, pt.y);
					}
				}
			}
		}

		// Fallback if extreme cant pushed a raw corner behind z=0.
		if (!std::isfinite(minTanX) || !std::isfinite(maxTanX) || maxTanX <= minTanX ||
			!std::isfinite(minTanY) || !std::isfinite(maxTanY) || maxTanY <= minTanY) {
			const float tanHalfX = std::max({ -eyeL.proj[0], eyeL.proj[1], -eyeR.proj[0], eyeR.proj[1] });
			const float tanBottom = std::max(-eyeL.proj[2], -eyeR.proj[2]);
			const float tanTop = std::max(eyeL.proj[3], eyeR.proj[3]);
			minTanX = -tanHalfX;
			maxTanX = tanHalfX;
			minTanY = -tanBottom;
			maxTanY = tanTop;
		}

		result.rawUnionTangents = { minTanX, maxTanX, minTanY, maxTanY };

		const float spanX = maxTanX - minTanX;
		const float spanY = maxTanY - minTanY;
		const float dx = spanX / static_cast<float>(n);
		const float dy = spanY / static_cast<float>(n);

		const int stride = n + 1;
		std::vector<uint8_t> visL(static_cast<std::size_t>(stride) * stride, 0);
		std::vector<uint8_t> visR(static_cast<std::size_t>(stride) * stride, 0);

		HMDRectTangents eyeBox[2] = {
			{ std::numeric_limits<float>::infinity(), -std::numeric_limits<float>::infinity(),
				std::numeric_limits<float>::infinity(), -std::numeric_limits<float>::infinity() },
			{ std::numeric_limits<float>::infinity(), -std::numeric_limits<float>::infinity(),
				std::numeric_limits<float>::infinity(), -std::numeric_limits<float>::infinity() }
		};

		for (int iy = 0; iy <= n; ++iy) {
			const float ty = minTanY + static_cast<float>(iy) * dy;
			const float hy = ty * depth;
			for (int ix = 0; ix <= n; ++ix) {
				const float tx = minTanX + static_cast<float>(ix) * dx;
				const float hx = tx * depth;
				const std::size_t idx = static_cast<std::size_t>(iy) * stride + ix;

				const bool lOk = IsHeadPointVisibleInEye(hx, hy, -depth, eyeL);
				const bool rOk = IsHeadPointVisibleInEye(hx, hy, -depth, eyeR);
				visL[idx] = lOk ? 1 : 0;
				visR[idx] = rOk ? 1 : 0;

				if (lOk) {
					eyeBox[0].left = std::min(eyeBox[0].left, tx);
					eyeBox[0].right = std::max(eyeBox[0].right, tx);
					eyeBox[0].bottom = std::min(eyeBox[0].bottom, ty);
					eyeBox[0].top = std::max(eyeBox[0].top, ty);
				}
				if (rOk) {
					eyeBox[1].left = std::min(eyeBox[1].left, tx);
					eyeBox[1].right = std::max(eyeBox[1].right, tx);
					eyeBox[1].bottom = std::min(eyeBox[1].bottom, ty);
					eyeBox[1].top = std::max(eyeBox[1].top, ty);
				}
			}
		}

		for (int e = 0; e < 2; ++e) {
			result.perEyeUnmasked[e] = eyeBox[e].IsValid() ? eyeBox[e] : result.rawUnionTangents;
		}

		// Largest inscribed axis-aligned rectangle inside binocularly unmasked cells.
		// Requiring all 4 corners of each retained grid cell to be visible prevents
		// the chosen rectangle from clipping diagonal mask triangles.
		std::vector<int> heights(n, 0);
		std::vector<int> stack;
		stack.reserve(n + 1);

		int bestCells = 0;
		float bestCenterDist = std::numeric_limits<float>::infinity();
		int bestLeft = 0, bestRight = 0, bestBottom = 0, bestTop = 0;
		const float rawMidX = result.rawUnionTangents.CenterX();

		for (int r = 0; r < n; ++r) {
			for (int c = 0; c < n; ++c) {
				const std::size_t i00 = static_cast<std::size_t>(r) * stride + c;
				const std::size_t i10 = i00 + 1;
				const std::size_t i01 = static_cast<std::size_t>(r + 1) * stride + c;
				const std::size_t i11 = i01 + 1;
				const bool cellOk =
					visL[i00] && visL[i10] && visL[i01] && visL[i11] &&
					visR[i00] && visR[i10] && visR[i01] && visR[i11];
				heights[c] = cellOk ? (heights[c] + 1) : 0;
			}

			stack.clear();
			for (int c = 0; c <= n; ++c) {
				const int h = (c < n) ? heights[c] : 0;
				while (!stack.empty() && heights[stack.back()] >= h) {
					const int height = heights[stack.back()];
					stack.pop_back();
					if (height <= 0)
						continue;
					const int leftCol = stack.empty() ? 0 : (stack.back() + 1);
					const int rightCol = c;  // exclusive
					const int width = rightCol - leftCol;
					const int areaCells = width * height;
					if (areaCells <= 0)
						continue;

					const float candMidX =
						minTanX + 0.5f * static_cast<float>(leftCol + rightCol) * dx;
					const float centerDist = std::abs(candMidX - rawMidX);
					const bool strictlyLarger = areaCells > bestCells;
					const bool nearTieBetterCentered =
						(areaCells == bestCells && centerDist < bestCenterDist);
					if (strictlyLarger || nearTieBetterCentered) {
						bestCells = areaCells;
						bestCenterDist = centerDist;
						bestLeft = leftCol;
						bestRight = rightCol;
						bestTop = r + 1;  // exclusive
						bestBottom = (r + 1) - height;
					}
				}
				stack.push_back(c);
			}
		}

		if (bestCells <= 0)
			return result;

		result.safeTangents = {
			minTanX + static_cast<float>(bestLeft) * dx,
			minTanX + static_cast<float>(bestRight) * dx,
			minTanY + static_cast<float>(bestBottom) * dy,
			minTanY + static_cast<float>(bestTop) * dy
		};
		if (!result.safeTangents.IsValid())
			return result;

		const float rawArea = result.rawUnionTangents.Area();
		result.safeAreaFractionOfRaw =
			(rawArea > 0.0f) ? (result.safeTangents.Area() / rawArea) : 0.0f;

		result.rawUvMinX = (result.safeTangents.left - minTanX) / spanX;
		result.rawUvMaxX = (result.safeTangents.right - minTanX) / spanX;
		// Screen/ImGui Y runs top -> bottom (maxTanY -> minTanY).
		result.rawUvMinY = (maxTanY - result.safeTangents.top) / spanY;
		result.rawUvMaxY = (maxTanY - result.safeTangents.bottom) / spanY;
		result.valid = true;
		return result;
	}

	/// Build a human-readable corner check for a head-space quad centered at
	/// `(offsetX, offsetY, offsetZ)` of physical width `panelW` and height `panelH`.
	struct PanelVisibilityCheck
	{
		bool valid = false;
		bool allCornersVisible = false;
		bool occludedInLeft = false;
		bool occludedInRight = false;
		bool leftEdgeClipped = false;
		bool rightEdgeClipped = false;
		bool topEdgeClipped = false;
		bool bottomEdgeClipped = false;
	};

	inline PanelVisibilityCheck CheckHeadPanelVisibility(
		float offsetX, float offsetY, float offsetZ,
		float panelW, float panelH,
		const HMDEyeGeometry& eyeL, const HMDEyeGeometry& eyeR) noexcept
	{
		PanelVisibilityCheck out;
		if (!detail::HasValidProj(eyeL.proj) || !detail::HasValidProj(eyeR.proj) ||
			offsetZ >= -1e-3f || panelW <= 0.0f || panelH <= 0.0f) {
			return out;
		}
		out.valid = true;

		const float hx = 0.5f * panelW;
		const float hy = 0.5f * panelH;
		// Check corners + edge midpoints so domed corner masks and bowed side masks both register.
		const float sampleX[3] = { offsetX - hx, offsetX, offsetX + hx };
		const float sampleY[3] = { offsetY - hy, offsetY, offsetY + hy };

		bool anyOccluded = false;
		for (int iy = 0; iy < 3; ++iy) {
			for (int ix = 0; ix < 3; ++ix) {
				const bool lOk = IsHeadPointVisibleInEye(sampleX[ix], sampleY[iy], offsetZ, eyeL);
				const bool rOk = IsHeadPointVisibleInEye(sampleX[ix], sampleY[iy], offsetZ, eyeR);
				if (!lOk || !rOk) {
					anyOccluded = true;
					if (!lOk)
						out.occludedInLeft = true;
					if (!rOk)
						out.occludedInRight = true;
					if (ix == 0)
						out.leftEdgeClipped = true;
					if (ix == 2)
						out.rightEdgeClipped = true;
					if (iy == 0)
						out.bottomEdgeClipped = true;
					if (iy == 2)
						out.topEdgeClipped = true;
				}
			}
		}
		out.allCornersVisible = !anyOccluded;
		return out;
	}
}
