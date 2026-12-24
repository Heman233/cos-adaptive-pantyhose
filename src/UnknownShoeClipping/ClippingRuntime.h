#pragma once

#include "UnknownShoeClipping/ClipPlanner.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace CosAdaptive::Clipping
{
	enum class ShapeFitState : std::uint8_t
	{
		disabled,
		missingFeet,
		noSafeVertices,
		applied,
		reduced,
		skippedForPenetration
	};

	enum class ClippingState : std::uint8_t
	{
		disabled,
		noShoeSurface,
		noCandidate,
		applied
	};

	struct RuntimeStatus
	{
		std::string text;
		ShapeFitState shapeFitState{ ShapeFitState::disabled };
		ClippingState clippingState{ ClippingState::disabled };
		bool shapeFitApplied{ false };
		bool clippingApplied{ false };
		bool shapeFitReduced{ false };
		bool shapeFitSkippedForPenetration{ false };
		std::size_t movedVertices{};
		std::size_t hiddenTriangles{};
		std::size_t surfaceDirectTriangles{};
		std::size_t surfaceEdgeTriangles{};
		std::size_t toeDirectTriangles{};
		std::size_t toeEdgeTriangles{};
		std::size_t footSoleIslandTriangles{};
		std::size_t footSoleBridgeTriangles{};
		std::size_t manualHiddenTriangles{};
		std::size_t manualKeptTriangles{};
	};

	struct MaskPainterPart
	{
		std::string shapeName;
		std::uint64_t topology{};
		std::uint32_t subdivision{ 1 };
		std::vector<std::uint32_t> parentTriangle;
		std::vector<std::uint32_t> refinedParents;
		std::vector<Vec3> vertices;
		std::vector<Vec3> normals;
		std::vector<std::array<std::uint32_t, 3>> triangles;
		std::vector<std::uint8_t> autoHidden;
		std::vector<std::uint32_t> savedHidden;
		std::vector<std::uint32_t> savedKeepVisible;
		bool savedStale{ false };
	};

	struct MaskPainterSession
	{
		std::string profileId;
		std::string stockingKey;
		std::string shoeKey;
		std::string shoeName;
		float heelElevation{};
		std::vector<std::pair<std::string, float>> channels;
		std::vector<MaskPainterPart> parts;
		std::vector<Vec3> shoeVertices;
		std::vector<Vec3> shoeNormals;
		std::vector<std::array<std::uint32_t, 3>> shoeTriangles;
	};

	struct MaskPainterLoadResult
	{
		std::uint64_t requestId{};
		bool complete{ false };
		bool succeeded{ false };
		std::string message;
		std::shared_ptr<const MaskPainterSession> session;
	};

	struct MaskPainterHintResult
	{
		std::uint64_t requestId{};
		bool complete{ false };
		bool succeeded{ false };
		std::string message;
		std::vector<std::vector<std::uint32_t>> suggestedHidden;
	};

	struct MaskPainterPartSave
	{
		std::string shapeName;
		std::uint64_t topology{};
		std::uint32_t subdivision{ 1 };
		std::vector<std::uint32_t> hidden;
		std::vector<std::uint32_t> keepVisible;
		std::vector<std::uint32_t> refinedParents;
	};

	struct MaskPainterSaveResult
	{
		std::uint64_t requestId{};
		bool complete{ false };
		bool succeeded{ false };
		std::string message;
	};

	class Runtime final
	{
	public:
		static Runtime& GetSingleton();

		void Register();
		void SetTuning(
			int a_surfaceStrength,
			int a_toeStrength,
			bool a_islandCleanup,
			std::uint32_t a_surfaceCurveVersion = 2);
		void SetTuning(
			int a_surfaceStrength,
			int a_toeStrength,
			bool a_islandCleanup,
			bool a_fitShape,
			int a_fitStrength,
			std::uint32_t a_surfaceCurveVersion = 2);
		void SetShapeFitTuning(
			bool a_fitShape,
			int a_fitStrength);
		[[nodiscard]] RuntimeStatus GetStatus() const;
		[[nodiscard]] std::uint64_t RequestMaskPainter();
		[[nodiscard]] MaskPainterLoadResult GetMaskPainterResult(
			std::uint64_t a_requestId) const;
		void RequestMaskPainterGeometryRefresh(
			std::uint64_t a_sessionRequestId);
		[[nodiscard]] std::uint64_t RequestMaskPainterHint(
			std::uint64_t a_sessionRequestId);
		[[nodiscard]] MaskPainterHintResult GetMaskPainterHintResult(
			std::uint64_t a_requestId) const;
		void CloseMaskPainter();
		[[nodiscard]] std::uint64_t SaveMaskPainter(
			std::uint64_t a_sessionRequestId,
			std::vector<MaskPainterPartSave> a_parts);
		[[nodiscard]] MaskPainterSaveResult GetMaskPainterSaveResult(
			std::uint64_t a_requestId) const;
		void SetMorphPreviewActive(bool a_active);
		void RequestEvaluation(std::string_view a_reason);
		void RestoreNow(std::string_view a_reason);
		void OnDisable(std::string_view a_reason);

	private:
		struct Impl;

		Runtime();
		~Runtime();
		Runtime(const Runtime&) = delete;
		Runtime& operator=(const Runtime&) = delete;

		std::unique_ptr<Impl> m_impl;
	};
}
