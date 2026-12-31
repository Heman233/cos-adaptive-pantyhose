/*
 * Adjustable Pantyhose
 * Copyright (C) 2026 Cos Adaptive Pantyhose contributors
 *
 * Diagnostic-only auto-fit observation. This code is compiled only when
 * COS_AUTO_FIT_DIAGNOSTIC_BUILD is defined and never changes game state.
 */

#pragma once

#ifdef COS_AUTO_FIT_DIAGNOSTIC_BUILD

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace CosAdaptive::AutoFitDiagnostics
{
	enum class PluginEvent : std::uint8_t
	{
		requestEvaluation,
		evaluateMain,
		restoreApplied,
		applyPlanStarted,
		applyPlanCommitted,
		shapeFitWorkerStarted,
		shapeFitWorkerReady,
		shapeFitCacheHit,
		cacheDisplacementApplied,
		cacheDisplacementRejected,
		pristineBaselineEstablished,
		maskRecomposed,
		maskApplied,
		skeemodelUpdateQueued,
		skeemodelUpdateExecuted,
		morphUpdate,
		restoreCompleted
	};

	enum class FitPresence : std::uint8_t
	{
		present,
		missing,
		indeterminate,
		unavailable
	};

	struct MorphObservation
	{
		std::string channel;
		std::optional<float> namespacedValue;
		std::optional<float> aggregateValue;
		std::vector<std::pair<std::string, float>> keys;
	};

	struct ShapeObservation
	{
		std::string shapeName;
		std::uintptr_t geometryIdentity{};
		std::uintptr_t skinIdentity{};
		std::uintptr_t partitionIdentity{};
		std::uint32_t vertexCount{};
		std::uint32_t triangleCount{};
		std::uint32_t partitionCount{};
		std::uint64_t layoutFingerprint{};
		std::uint64_t topologyFingerprint{};
		std::uint64_t vertexPositionFingerprint{};
		std::optional<std::uint64_t> vertexNormalFingerprint;
		std::uint64_t affectedPositionFingerprint{};
		std::optional<std::uint64_t> affectedNormalFingerprint;
		std::size_t affectedVertexCount{};
		float maxFitOffset{};
		float averageFitOffset{};
		std::optional<float> maxDistanceFromBaselineFit;
		std::optional<float> averageDistanceFromBaselineFit;
		FitPresence fitPresence{ FitPresence::unavailable };
		bool fitPartitionOwned{};
		bool appearanceMaskExists{};
		bool appearanceMaskStale{};
		bool shoeMaskExists{};
		bool shoeMaskStale{};
		std::optional<std::size_t> maskAppliedVertices;
		std::optional<std::size_t> maskAppliedTriangles;
		bool subdivisionExists{};
		bool subdivisionApplied{};
		bool subdivisionMappingSupported{};
		std::string unavailable;
	};

	struct Observation
	{
		bool available{};
		std::string unavailable;
		std::string profileId;
		std::string stockingKey;
		std::string shoeKey;
		std::vector<MorphObservation> morphs;
		std::vector<ShapeObservation> shapes;
	};

	struct StartMetadata
	{
		std::string triggerKind;
		std::string resultSource;
		int shapeFitStrength{};
		std::string bodymorphVersion;
		bool v5CallbackRegistered{};
		std::string note;
	};

	using TickPoster = std::function<bool(std::uint64_t)>;

	[[nodiscard]] bool Start(
		const std::filesystem::path& a_logPath,
		StartMetadata a_metadata,
		Observation a_baseline,
		TickPoster a_tickPoster);
	[[nodiscard]] bool Matches(
		std::string_view a_profileId,
		std::string_view a_stockingKey,
		std::string_view a_shoeKey);
	[[nodiscard]] bool IsActive();
	[[nodiscard]] std::uint64_t SessionId();
	void Submit(std::uint64_t a_sessionId, Observation a_observation);
	void Event(
		PluginEvent a_event,
		std::string_view a_detail);
	void Stop(std::string_view a_reason);
	void WatchPartition(
		std::uintptr_t a_skinAddress,
		std::uintptr_t a_partitionAddress,
		std::string_view a_shapeName);
}

#endif
