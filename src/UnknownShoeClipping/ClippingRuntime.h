#pragma once

#include "UnknownShoeClipping/ClipMaskStore.h"
#include "UnknownShoeClipping/StockingMeshRefreshTransaction.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace CosAdaptive::Clipping
{
	enum class ShapeFitState : std::uint8_t
	{
		disabled,
		pending,
		missingFeet,
		missingSourceWeights,
		missingTargetWeights,
		ambiguousFeet,
		calibrationRequired,
		rejectedFlips,
		rejectedStretch,
		noSafeVertices,
		applied,
		topologyFallback,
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
		std::size_t fittedBoundVertices{};
		std::size_t fitClearanceFixes{};
		std::size_t fitLocalFallbacks{};
		float shapeFitStrengthApplied{};
		std::uint32_t fitTargetPartitions{};
		std::size_t fitTargetVertices{};
		bool fitUsedSourceFeet{ false };
		std::size_t hiddenTriangles{};
		std::size_t surfaceDirectTriangles{};
		std::size_t surfaceEdgeTriangles{};
		std::size_t toeDirectTriangles{};
		std::size_t toeEdgeTriangles{};
		std::size_t footSoleIslandTriangles{};
		std::size_t footSoleBridgeTriangles{};
		std::size_t manualHiddenTriangles{};
		std::size_t manualKeptTriangles{};
		bool shapeFitSavePending{ false };
		int shapeFitSavePendingStrength{};
		ShapeFitState lastAutoCalibrationFailure{
			ShapeFitState::disabled
		};
	};

	enum class StockingMeshRefreshShapeStatus : std::uint8_t
	{
		trusted,
		skipped,
		notApplicable,
		failed
	};

	struct StockingMeshRefreshShape
	{
		std::string shapeName;
		StockingMeshRefreshShapeStatus status{
			StockingMeshRefreshShapeStatus::failed
		};
		std::string reason;
	};

	struct StockingMeshRefreshResult
	{
		std::vector<StockingMeshRefreshShape> shapes;
		std::size_t trustedShapes{};
		std::size_t restoredPristineShapes{};
		bool hasUsableShapes{};
		bool complete{};
	};

	[[nodiscard]] constexpr bool HasTrustedStockingMeshBaseline(
		const std::span<const StockingMeshRefreshShape> a_shapes) noexcept
	{
		return std::ranges::any_of(
			a_shapes,
			[](const auto& a_shape) {
				return a_shape.status ==
				       StockingMeshRefreshShapeStatus::trusted;
			});
	}

	[[nodiscard]] inline bool
	NeedsFlatReferenceCaptureForAutoCalibration(
		const std::span<const StockingMeshRefreshShape> a_shapes) noexcept
	{
		if (HasTrustedStockingMeshBaseline(a_shapes))
		{
			return false;
		}
		return std::ranges::any_of(
			a_shapes,
			[](const auto& a_shape) {
				return a_shape.status ==
					       StockingMeshRefreshShapeStatus::skipped &&
				       (a_shape.reason ==
							"flat_reference_missing" ||
						a_shape.reason ==
							"flat_reference_binding_mismatch");
			});
	}

	[[nodiscard]] inline bool ShouldCaptureFlatFootReference(
		const bool a_hasNoHeel,
		const float a_noheel) noexcept
	{
		return a_hasNoHeel &&
		       std::isfinite(a_noheel) &&
		       a_noheel >= 0.95F;
	}

	struct PersistedShapeFitShoe
	{
		std::string profileId;
		std::string stockingKey;
		std::string shoeKey;
		std::string shoeName;
		std::string updatedAt;
		int strength{};
		std::size_t movedVertices{};
	};

	struct PersistedMaskShoe
	{
		std::string profileId;
		std::string shoeKey;
		std::size_t recordCount{};
		std::size_t hiddenTriangles{};
	};

	struct PersistedDataMutationResult
	{
		bool succeeded{ true };
		bool changed{ false };
		std::string message;
	};

	struct MaskPainterPart
	{
		std::string shapeName;
		std::uint64_t topology{};
		std::uint64_t runtimeTopology{};
		std::uint64_t refinedRuntimeTopology{};
		std::uint32_t subdivision{ 1 };
		std::vector<std::uint32_t> parentTriangle;
		std::vector<std::uint32_t> refinedParents;
		std::vector<Vec3> vertices;
		std::vector<Vec3> normals;
		std::vector<std::array<std::uint32_t, 3>> triangles;
		std::vector<std::uint8_t> autoHidden;
		std::vector<std::uint32_t> savedHidden;
		std::vector<std::uint32_t> savedKeepVisible;
		std::vector<std::uint32_t> contextHidden;
		std::vector<std::uint32_t> contextKeepVisible;
		bool savedStale{ false };
	};

	struct MaskPainterSession
	{
		std::string profileId;
		std::string stockingKey;
		std::string shoeKey;
		std::string shoeName;
		MaskScope scope{ MaskScope::shoe };
		bool barefoot{};
		bool shoeGeometryAvailable{};
		std::string shoeGeometryReason;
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
		bool geometryRefreshStale{ false };
		std::string message;
		std::string geometryRefreshMessage;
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
			int a_fitStrength,
			bool a_requestEvaluation = true);
		void SetFootReferenceState(
			bool a_hasNoHeel,
			float a_noheel);
		[[nodiscard]] RuntimeStatus GetStatus() const;
		[[nodiscard]] std::vector<PersistedShapeFitShoe>
		GetPersistedShapeFitShoes();
		[[nodiscard]] std::vector<PersistedMaskShoe>
		GetPersistedMaskShoes();
		[[nodiscard]] bool CommitPendingShapeFitResult(
			std::string_view a_profileId,
			std::string_view a_stockingKey,
			std::string_view a_shoeKey);
		[[nodiscard]] PersistedDataMutationResult DeletePersistedShoeData(
			std::string_view a_profileId,
			std::string_view a_shoeKey);
		[[nodiscard]] PersistedDataMutationResult ClearPersistedExperimentData();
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
		void RefreshMaskPainterAfterMorphUpdate();
		[[nodiscard]] StockingMeshRefreshResult
		RefreshCurrentStockingMesh(
			std::string_view a_reason,
			StockingMeshBaseCommitMode a_commitMode =
				StockingMeshBaseCommitMode::immediate,
			std::uint64_t a_transactionId = 0,
			bool a_allowUnverifiedPristineRestore = false);
		[[nodiscard]] bool ActivateDeferredStockingMeshBase(
			std::uint64_t a_transactionId,
			std::string_view a_reason);
		[[nodiscard]] bool CommitDeferredStockingMeshBase(
			std::uint64_t a_transactionId,
			std::string_view a_reason);
		[[nodiscard]] bool RollbackDeferredStockingMeshBase(
			std::uint64_t a_transactionId,
			std::string_view a_reason);
		[[nodiscard]] std::uint64_t
		PendingDeferredStockingMeshBaseTransaction() const;
		void ContinueDeferredStockingMeshBaseForAutoCalibration(
			std::uint64_t a_transactionId);
		void NotifyKnownMorphModelUpdateCompleted(
			bool a_reapplySavedShapeFit = false);
		[[nodiscard]] StockingMeshRefreshResult
		ValidateShapeFitBaseline(std::string_view a_reason);
		void ResetShapeFitSession();
		void OnBarefootSnapshot(std::string_view a_reason);
		void RequestPostLoadRecovery();
		void RequestSceneChangeRecovery();
#ifdef COS_SCENE_RECONSTRUCTION_DIAGNOSTIC_BUILD
		void LogSceneReconstructionEvent(
			std::string_view a_event,
			std::string_view a_detail);
#endif
		void RequestShapeFitCalibration(
			std::string_view a_reason,
			std::uint64_t a_autoCalibrationTransaction = 0);
		void RequestEvaluation(std::string_view a_reason);
		void RestoreActiveNow(std::string_view a_reason);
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
