/*
 * Adjustable Pantyhose
 * Copyright (C) 2026 Cos Adaptive Pantyhose contributors
 *
 * Diagnostic-only auto-fit observation. This code is compiled only when
 * COS_AUTO_FIT_DIAGNOSTIC_BUILD is defined and never changes game state.
 */

#include "pch.h"
#include "AutoFitDiagnostics.h"

#ifdef COS_AUTO_FIT_DIAGNOSTIC_BUILD

#include <windows.h>

#include <array>
#include <condition_variable>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <fstream>
#include <iomanip>
#include <sstream>
#include <thread>

namespace
{
	using namespace CosAdaptive::AutoFitDiagnostics;

	constexpr auto kPollInterval = std::chrono::seconds{ 1 };
	constexpr auto kHardDuration = std::chrono::seconds{ 120 };
	constexpr double kFloatTolerance = 1.0e-6;

	struct Transition
	{
		bool any{};
		bool morphChanged{};
		bool geometryReplaced{};
		bool skinReplaced{};
		bool partitionReplaced{};
		bool topologyChanged{};
		bool inPlaceVertexChange{};
		bool fitLost{};
		bool maskApplicationLost{};
		bool maskStale{};
		bool subdivisionInvalid{};
	};

	struct EventRecord
	{
		std::uint64_t sequence{};
		double elapsedSeconds{};
		PluginEvent event{};
		std::string detail;
	};

	struct ChangeRecord
	{
		double elapsedSeconds{};
		std::string classification;
		std::vector<EventRecord> coincidentEvents;
		std::optional<double> intervalSincePreviousAnyChangeSeconds;
		std::optional<double> intervalSincePreviousGeometryChangeSeconds;
	};

	struct State
	{
		std::mutex mutex;
		std::condition_variable cv;
		std::thread timer;
		std::ofstream log;

		bool active{};
		bool inFlight{};
		std::uint64_t sessionId{};
		std::uint64_t sampleCount{};
		std::uint64_t eventSequence{};
		std::chrono::steady_clock::time_point started{};
		StartMetadata metadata;
		Observation baseline;
		Observation previous;
		TickPoster tickPoster;

		std::vector<EventRecord> events;
		std::vector<ChangeRecord> changes;
		std::vector<double> changeIntervals;
		std::optional<double> lastAnyChangeSeconds;
		std::optional<double> lastGeometryChangeSeconds;
		std::optional<double> firstChangeSeconds;
		std::optional<double> firstFitLossSeconds;
		std::uint64_t geometryChangeCount{};
		std::string stopReason;
		Transition accumulated;
	};

	auto GetState() -> State&
	{
		static State state;
		return state;
	}

	const char* EventName(const PluginEvent a_event)
	{
		switch (a_event) {
		case PluginEvent::requestEvaluation:
			return "RequestEvaluation";
		case PluginEvent::evaluateMain:
			return "EvaluateMain";
		case PluginEvent::restoreApplied:
			return "RestoreAppliedDetailed";
		case PluginEvent::applyPlanStarted:
			return "ApplyPlan.started";
		case PluginEvent::applyPlanCommitted:
			return "ApplyPlan.committed";
		case PluginEvent::shapeFitWorkerStarted:
			return "ShapeFitWorker.started";
		case PluginEvent::shapeFitWorkerReady:
			return "ShapeFitWorker.ready";
		case PluginEvent::shapeFitCacheHit:
			return "ShapeFit.cache_hit";
		case PluginEvent::cacheDisplacementApplied:
			return "CacheDisplacement.applied";
		case PluginEvent::cacheDisplacementRejected:
			return "CacheDisplacement.rejected";
		case PluginEvent::pristineBaselineEstablished:
			return "Pristine.baseline_established";
		case PluginEvent::maskRecomposed:
			return "Mask.recomposed";
		case PluginEvent::maskApplied:
			return "Mask.applied";
		case PluginEvent::skeemodelUpdateQueued:
			return "SKEE.ModelUpdate.queued";
		case PluginEvent::skeemodelUpdateExecuted:
			return "SKEE.ModelUpdate.executed";
		case PluginEvent::morphUpdate:
			return "Plugin.MorphUpdate";
		case PluginEvent::restoreCompleted:
			return "Restore.completed";
		}
		return "unknown";
	}

	const char* PresenceName(const FitPresence a_presence)
	{
		switch (a_presence) {
		case FitPresence::present:
			return "present";
		case FitPresence::missing:
			return "missing";
		case FitPresence::indeterminate:
			return "indeterminate";
		case FitPresence::unavailable:
			return "unavailable";
		}
		return "unavailable";
	}

	auto JsonOptionalFloat(
		const std::optional<float> a_value) -> json
	{
		return a_value.has_value() ?
			json(*a_value) :
			json("unavailable");
	}

	auto JsonOptionalSize(
		const std::optional<std::size_t> a_value) -> json
	{
		return a_value.has_value() ?
			json(*a_value) :
			json("unavailable");
	}

	auto ObservationJson(
		const Observation& a_observation,
		const std::uint64_t a_sample,
		const double a_elapsed) -> json
	{
		json shapes = json::array();
		for (const auto& shape : a_observation.shapes) {
			shapes.push_back({
				{ "shape", shape.shapeName },
				{ "geometryIdentity", shape.geometryIdentity },
				{ "skinIdentity", shape.skinIdentity },
				{ "partitionIdentity", shape.partitionIdentity },
				{ "vertexCount", shape.vertexCount },
				{ "triangleCount", shape.triangleCount },
				{ "partitionCount", shape.partitionCount },
				{
					"layoutFingerprint",
					std::format("{:016X}", shape.layoutFingerprint)
				},
				{
					"topologyFingerprint",
					std::format("{:016X}", shape.topologyFingerprint)
				},
				{
					"vertexPositionFingerprint",
					std::format(
						"{:016X}",
						shape.vertexPositionFingerprint)
				},
				{
					"vertexNormalFingerprint",
					shape.vertexNormalFingerprint.has_value() ?
						json(std::format(
							"{:016X}",
							*shape.vertexNormalFingerprint)) :
						json("unavailable")
				},
				{
					"affectedPositionFingerprint",
					std::format(
						"{:016X}",
						shape.affectedPositionFingerprint)
				},
				{
					"affectedNormalFingerprint",
					shape.affectedNormalFingerprint.has_value() ?
						json(std::format(
							"{:016X}",
							*shape.affectedNormalFingerprint)) :
						json("unavailable")
				},
				{ "affectedVertices", shape.affectedVertexCount },
				{ "maxFitOffset", shape.maxFitOffset },
				{ "averageFitOffset", shape.averageFitOffset },
				{
					"maxDistanceFromBaselineFit",
					JsonOptionalFloat(
						shape.maxDistanceFromBaselineFit)
				},
				{
					"averageDistanceFromBaselineFit",
					JsonOptionalFloat(
						shape.averageDistanceFromBaselineFit)
				},
				{ "fitPresence", PresenceName(shape.fitPresence) },
				{ "fitPartitionOwned", shape.fitPartitionOwned },
				{
					"appearanceMask",
					{
						{ "exists", shape.appearanceMaskExists },
						{ "stale", shape.appearanceMaskStale }
					}
				},
				{
					"shoeMask",
					{
						{ "exists", shape.shoeMaskExists },
						{ "stale", shape.shoeMaskStale }
					}
				},
				{
					"maskAppliedVertices",
					JsonOptionalSize(shape.maskAppliedVertices)
				},
				{
					"maskAppliedTriangles",
					JsonOptionalSize(shape.maskAppliedTriangles)
				},
				{
					"subdivision",
					{
						{ "exists", shape.subdivisionExists },
						{ "applied", shape.subdivisionApplied },
						{
							"mappingSupported",
							shape.subdivisionMappingSupported
						}
					}
				},
				{
					"unavailable",
					shape.unavailable.empty() ?
						json(nullptr) :
						json(shape.unavailable)
				}
			});
		}

		json morphs = json::array();
		for (const auto& morph : a_observation.morphs) {
			json keys = json::array();
			for (const auto& [key, value] : morph.keys) {
				keys.push_back({ { "key", key }, { "value", value } });
			}
			morphs.push_back({
				{ "channel", morph.channel },
				{
					"namespaced",
					JsonOptionalFloat(morph.namespacedValue)
				},
				{
					"aggregate",
					JsonOptionalFloat(morph.aggregateValue)
				},
				{ "keys", std::move(keys) }
			});
		}

		return {
			{ "type", "sample" },
			{ "elapsedSeconds", a_elapsed },
			{ "sample", a_sample },
			{ "available", a_observation.available },
			{
				"unavailable",
				a_observation.unavailable.empty() ?
					json(nullptr) :
					json(a_observation.unavailable)
			},
			{ "profileId", a_observation.profileId },
			{ "stockingKey", a_observation.stockingKey },
			{ "shoeKey", a_observation.shoeKey },
			{ "morphs", std::move(morphs) },
			{ "shapes", std::move(shapes) }
		};
	}

	auto NearlyEqual(
		const float a_lhs,
		const float a_rhs,
		const double a_tolerance = kFloatTolerance) noexcept -> bool
	{
		return std::isfinite(a_lhs) &&
		       std::isfinite(a_rhs) &&
		       std::abs(
				   static_cast<double>(a_lhs) -
				   static_cast<double>(a_rhs)) <=
				   a_tolerance;
	}

	auto OptionalFloatEqual(
		const std::optional<float> a_lhs,
		const std::optional<float> a_rhs) noexcept -> bool
	{
		if (a_lhs.has_value() != a_rhs.has_value()) {
			return false;
		}
		return !a_lhs.has_value() ||
		       NearlyEqual(*a_lhs, *a_rhs);
	}

	auto MorphEqual(
		const MorphObservation& a_lhs,
		const MorphObservation& a_rhs) -> bool
	{
		if (a_lhs.channel != a_rhs.channel ||
		    !OptionalFloatEqual(
			    a_lhs.namespacedValue,
			    a_rhs.namespacedValue) ||
		    !OptionalFloatEqual(
			    a_lhs.aggregateValue,
			    a_rhs.aggregateValue) ||
		    a_lhs.keys.size() != a_rhs.keys.size()) {
			return false;
		}
		for (std::size_t index = 0;
		     index < a_lhs.keys.size();
		     ++index) {
			if (a_lhs.keys[index].first !=
				    a_rhs.keys[index].first ||
			    !NearlyEqual(
				    a_lhs.keys[index].second,
				    a_rhs.keys[index].second)) {
				return false;
			}
		}
		return true;
	}

	auto FindShape(
		const Observation& a_observation,
		const std::string_view a_shapeName) -> const ShapeObservation*
	{
		const auto iter = std::ranges::find_if(
			a_observation.shapes,
			[&](const auto& a_shape) {
				return a_shape.shapeName == a_shapeName;
			});
		return iter != a_observation.shapes.end() ?
			&*iter :
			nullptr;
	}

	auto Classify(
		const Observation& a_baseline,
		const Observation& a_previous,
		const Observation& a_current) -> Transition
	{
		Transition transition;
		for (const auto& currentMorph : a_current.morphs) {
			const auto previousMorph = std::ranges::find_if(
				a_previous.morphs,
				[&](const auto& a_morph) {
					return a_morph.channel ==
					       currentMorph.channel;
				});
			const auto baselineMorph = std::ranges::find_if(
				a_baseline.morphs,
				[&](const auto& a_morph) {
					return a_morph.channel ==
					       currentMorph.channel;
				});
			if (baselineMorph != a_baseline.morphs.end() &&
			    !MorphEqual(
				    *baselineMorph,
				    currentMorph)) {
				transition.morphChanged = true;
			}
			if (previousMorph !=
				    a_previous.morphs.end() &&
			    !MorphEqual(
				    *previousMorph,
				    currentMorph)) {
				transition.any = true;
				transition.morphChanged = true;
			}
		}

		for (const auto& baselineShape : a_baseline.shapes) {
			const auto* previousShape =
				FindShape(a_previous, baselineShape.shapeName);
			const auto* currentShape =
				FindShape(a_current, baselineShape.shapeName);
			if (currentShape == nullptr) {
				transition.any = true;
				transition.geometryReplaced = true;
				transition.fitLost = true;
				transition.maskApplicationLost =
					transition.maskApplicationLost ||
					baselineShape
							.maskAppliedVertices
							.value_or(0) !=
						0;
				continue;
			}
			if (previousShape == nullptr) {
				transition.any = true;
				transition.geometryReplaced = true;
			}
			const auto& previous =
				previousShape != nullptr ?
					*previousShape :
					baselineShape;
			const bool replaced =
				currentShape->geometryIdentity !=
					previous.geometryIdentity;
			const bool skinReplaced =
				currentShape->skinIdentity !=
					previous.skinIdentity;
			const bool partitionReplaced =
				currentShape->partitionIdentity !=
					previous.partitionIdentity;
			const bool topologyChanged =
				currentShape->vertexCount !=
					previous.vertexCount ||
				currentShape->triangleCount !=
					previous.triangleCount ||
				currentShape->layoutFingerprint !=
					previous.layoutFingerprint ||
				currentShape->topologyFingerprint !=
					previous.topologyFingerprint;
			const bool normalsChanged =
				currentShape->vertexNormalFingerprint
						.has_value() &&
				previous.vertexNormalFingerprint
						.has_value() &&
				currentShape->vertexNormalFingerprint !=
					previous.vertexNormalFingerprint;
			const bool inPlace =
				currentShape->partitionIdentity ==
					previous.partitionIdentity &&
				currentShape->layoutFingerprint ==
					previous.layoutFingerprint &&
				currentShape->topologyFingerprint ==
					previous.topologyFingerprint &&
				(currentShape
						 ->vertexPositionFingerprint !=
					 previous
						 .vertexPositionFingerprint ||
				 normalsChanged);
			transition.any = transition.any ||
				replaced ||
				skinReplaced ||
				partitionReplaced ||
				topologyChanged ||
				inPlace ||
				currentShape->fitPresence !=
					previous.fitPresence ||
				currentShape->appearanceMaskExists !=
					previous.appearanceMaskExists ||
				currentShape->appearanceMaskStale !=
					previous.appearanceMaskStale ||
				currentShape->shoeMaskExists !=
					previous.shoeMaskExists ||
				currentShape->shoeMaskStale !=
					previous.shoeMaskStale ||
				currentShape->subdivisionApplied !=
					previous.subdivisionApplied ||
				currentShape->subdivisionMappingSupported !=
					previous.subdivisionMappingSupported;
			transition.geometryReplaced =
				transition.geometryReplaced ||
				replaced;
			transition.skinReplaced =
				transition.skinReplaced ||
				skinReplaced;
			transition.partitionReplaced =
				transition.partitionReplaced ||
				partitionReplaced;
			transition.topologyChanged =
				transition.topologyChanged ||
				topologyChanged;
			transition.inPlaceVertexChange =
				transition.inPlaceVertexChange ||
				inPlace;
			transition.fitLost =
				transition.fitLost ||
				(baselineShape.fitPresence ==
					 FitPresence::present &&
				 currentShape->fitPresence ==
					 FitPresence::missing);
			transition.maskApplicationLost =
				transition.maskApplicationLost ||
				(baselineShape.maskAppliedVertices
						 .value_or(0) !=
					 0 &&
				 currentShape->maskAppliedVertices
						 .value_or(0) ==
					 0);
			transition.maskStale =
				transition.maskStale ||
				currentShape->appearanceMaskStale ||
				currentShape->shoeMaskStale;
			transition.subdivisionInvalid =
				transition.subdivisionInvalid ||
				(currentShape->subdivisionExists &&
				 !currentShape
					  ->subdivisionMappingSupported);
		}
		return transition;
	}

	auto ClassificationString(
		const Transition& a_transition) -> std::string
	{
		std::vector<std::string_view> parts;
		if (a_transition.morphChanged) {
			parts.push_back("morph");
		}
		if (a_transition.geometryReplaced) {
			parts.push_back("geometry_replaced");
		}
		if (a_transition.skinReplaced) {
			parts.push_back("skin_replaced");
		}
		if (a_transition.partitionReplaced) {
			parts.push_back("partition_replaced");
		}
		if (a_transition.topologyChanged) {
			parts.push_back("topology_changed");
		}
		if (a_transition.inPlaceVertexChange) {
			parts.push_back("in_place_vertices");
		}
		if (a_transition.fitLost) {
			parts.push_back("fit_lost");
		}
		if (a_transition.maskApplicationLost) {
			parts.push_back("mask_application_lost");
		}
		if (a_transition.maskStale) {
			parts.push_back("mask_stale");
		}
		if (a_transition.subdivisionInvalid) {
			parts.push_back("subdivision_mapping_invalid");
		}
		if (parts.empty()) {
			return a_transition.any ?
				std::string{"other_state_change"} :
				std::string{"unchanged"};
		}
		std::string result;
		for (std::size_t index = 0;
		     index < parts.size();
		     ++index) {
			if (index != 0) {
				result += "+";
			}
			result += parts[index];
		}
		return result;
	}

	auto UtcNow() -> std::string
	{
		const auto now = std::chrono::system_clock::now();
		const auto time = std::chrono::system_clock::to_time_t(now);
		std::tm utc{};
		(void)gmtime_s(&utc, &time);
		std::ostringstream stream;
		stream << std::put_time(&utc, "%Y-%m-%dT%H:%M:%SZ");
		return stream.str();
	}

	void WriteLine(
		State& a_state,
		json a_record)
	{
		if (!a_state.log.is_open()) {
			return;
		}
		a_record["utc"] = UtcNow();
		a_record["sessionId"] = a_state.sessionId;
		a_record["sample"] = a_state.sampleCount;
		a_record["profileId"] = a_state.baseline.profileId;
		a_record["stockingKey"] = a_state.baseline.stockingKey;
		a_record["shoeKey"] = a_state.baseline.shoeKey;
		a_state.log << a_record.dump() << '\n';
		a_state.log.flush();
	}

	void WriteSummaryLocked(
		State& a_state,
		const char* a_reason)
	{
		json intervals = json::array();
		for (const double interval : a_state.changeIntervals) {
			intervals.push_back(interval);
		}
		json changes = json::array();
		for (const auto& change : a_state.changes) {
			json events = json::array();
			for (const auto& event : change.coincidentEvents) {
				events.push_back({
					{ "sequence", event.sequence },
					{ "elapsedSeconds", event.elapsedSeconds },
					{ "event", EventName(event.event) },
					{ "detail", event.detail }
				});
			}
			changes.push_back({
				{ "elapsedSeconds", change.elapsedSeconds },
				{ "classification", change.classification },
				{
					"intervalSincePreviousAnyChangeSeconds",
					change.intervalSincePreviousAnyChangeSeconds
							.has_value() ?
						json(*change
								  .intervalSincePreviousAnyChangeSeconds) :
						json(nullptr)
				},
				{
					"intervalSincePreviousGeometryChangeSeconds",
					change.intervalSincePreviousGeometryChangeSeconds
							.has_value() ?
						json(*change
								  .intervalSincePreviousGeometryChangeSeconds) :
						json(nullptr)
				},
				{ "coincidentEvents", std::move(events) }
			});
		}
		json lastEvents = json::array();
		const std::size_t first =
			a_state.events.size() > 16 ?
				a_state.events.size() - 16 :
				0;
		for (std::size_t index = first;
		     index < a_state.events.size();
		     ++index) {
			const auto& event = a_state.events[index];
			lastEvents.push_back({
				{ "sequence", event.sequence },
				{ "elapsedSeconds", event.elapsedSeconds },
				{ "event", EventName(event.event) },
				{ "detail", event.detail }
			});
		}
		WriteLine(
			a_state,
			{
				{ "type", "summary" },
				{ "reason", a_reason },
				{ "sampleCount", a_state.sampleCount },
				{ "initialFitEstablished", true },
				{ "initialFitSeconds", 0.0 },
				{
					"firstChangeSeconds",
					a_state.firstChangeSeconds.has_value() ?
						json(*a_state.firstChangeSeconds) :
						json(nullptr)
				},
				{
					"firstFitLossSeconds",
					a_state.firstFitLossSeconds.has_value() ?
						json(*a_state.firstFitLossSeconds) :
						json(nullptr)
				},
				{
					"geometryChangeCount",
					a_state.geometryChangeCount
				},
				{ "changeIntervals", std::move(intervals) },
				{ "changes", std::move(changes) },
				{
					"morphChanged",
					a_state.accumulated.morphChanged
				},
				{
					"geometryReplaced",
					a_state.accumulated.geometryReplaced
				},
				{
					"skinReplaced",
					a_state.accumulated.skinReplaced
				},
				{
					"partitionReplaced",
					a_state.accumulated.partitionReplaced
				},
				{
					"topologyChanged",
					a_state.accumulated.topologyChanged
				},
				{
					"inPlaceVertexChange",
					a_state.accumulated
						.inPlaceVertexChange
				},
				{
					"shapeFitLost",
					a_state.accumulated.fitLost
				},
				{
					"maskStale",
					a_state.accumulated.maskStale
				},
				{
					"maskApplicationLost",
					a_state.accumulated
						.maskApplicationLost
				},
				{
					"subdivisionMappingInvalid",
					a_state.accumulated
						.subdivisionInvalid
				},
				{
					"threeInterChangeIntervalsObserved",
					a_state.changeIntervals.size() >= 3
				},
				{
					"periodicConclusion",
					a_state.changeIntervals.size() >= 3 ?
						json("three_or_more_inter_change_intervals_observed") :
						json("insufficient_intervals")
				},
				{
					"unresolved",
					json::array({
						"display_layer_without_data_change",
						"unattributed_external_writer"
					})
				},
				{ "recentPluginEvents", std::move(lastEvents) }
			});
	}

	void JoinFinishedThread(State& a_state)
	{
		if (a_state.timer.joinable() &&
		    !a_state.active) {
			a_state.timer.join();
		}
	}

	constexpr std::size_t kCaptureStackFrames = 20;
	constexpr std::size_t kCaptureLineBytes = 4096;

	struct CapturePendingWrite
	{
		bool active{};
		bool slotHit{};
		std::uintptr_t faultAddress{};
		std::uintptr_t exceptionAddress{};
		std::uintptr_t oldValue{};
		PVOID frames[kCaptureStackFrames]{};
		std::size_t frameCount{};
	};

	thread_local CapturePendingWrite g_capturePending;
	std::atomic<bool> g_captureArmed{ false };
	std::atomic<HANDLE> g_captureFile{ INVALID_HANDLE_VALUE };
	std::atomic<PVOID> g_captureHandler{ nullptr };
	std::atomic<std::uintptr_t> g_captureSlot{};
	std::atomic<std::uintptr_t> g_capturePage{};
	std::atomic<DWORD> g_capturePageSize{};
	std::atomic<DWORD> g_captureOldProtect{};
	std::atomic<std::uint64_t> g_captureEventCount{};
	char g_captureShape[128]{};

	void CaptureWriteText(
		const char* a_text,
		const std::size_t a_length)
	{
		const auto file =
			g_captureFile.load(std::memory_order_acquire);
		if (file == INVALID_HANDLE_VALUE ||
		    a_text == nullptr ||
		    a_length == 0)
		{
			return;
		}
		DWORD written = 0;
		::WriteFile(
			file,
			a_text,
			static_cast<DWORD>(a_length),
			&written,
			nullptr);
	}

	void CaptureWriteLine(const std::string_view a_text)
	{
		CaptureWriteText(a_text.data(), a_text.size());
	}

	bool CaptureOpenFile(const std::filesystem::path& a_path)
	{
		auto file = g_captureFile.load(std::memory_order_acquire);
		if (file == INVALID_HANDLE_VALUE) {
			const HANDLE opened = ::CreateFileW(
				a_path.c_str(),
				FILE_APPEND_DATA,
				FILE_SHARE_READ | FILE_SHARE_WRITE |
					FILE_SHARE_DELETE,
				nullptr,
				OPEN_ALWAYS,
				FILE_ATTRIBUTE_NORMAL,
				nullptr);
			if (opened == INVALID_HANDLE_VALUE) {
				return false;
			}
			HANDLE expected = INVALID_HANDLE_VALUE;
			if (!g_captureFile.compare_exchange_strong(
				    expected,
				    opened,
				    std::memory_order_acq_rel)) {
				::CloseHandle(opened);
				file = expected;
			} else {
				file = opened;
			}
		}
		CaptureWriteLine(
			std::format(
				"=== rebuild capture session pid={} ===\n",
				::GetCurrentProcessId()));
		return true;
	}

	bool CaptureModuleInfo(
		const std::uintptr_t a_address,
		char* a_module,
		const std::size_t a_moduleBytes,
		std::uintptr_t& a_base)
	{
		if (a_address == 0 || a_module == nullptr ||
		    a_moduleBytes == 0) {
			return false;
		}
		HMODULE module = nullptr;
		if (!::GetModuleHandleExW(
			    GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
				    GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
			    reinterpret_cast<LPCWSTR>(a_address),
			    &module) ||
		    module == nullptr) {
			return false;
		}
		wchar_t path[MAX_PATH]{};
		const DWORD length =
			::GetModuleFileNameW(module, path, MAX_PATH);
		if (length == 0) {
			return false;
		}
		const auto bytes = ::WideCharToMultiByte(
			CP_UTF8,
			0,
			path,
			-1,
			a_module,
			static_cast<int>(a_moduleBytes),
			nullptr,
			nullptr);
		if (bytes <= 0) {
			return false;
		}
		a_base = reinterpret_cast<std::uintptr_t>(module);
		return true;
	}

	bool CaptureModuleShortName(
		const std::uintptr_t a_address,
		char* a_module,
		const std::size_t a_moduleBytes,
		std::uintptr_t& a_base)
	{
		char full[1024]{};
		if (!CaptureModuleInfo(
			    a_address,
			    full,
			    sizeof(full),
			    a_base)) {
			return false;
		}
		const char* base = full;
		for (const char* cursor = full;
		     *cursor != '\0';
		     ++cursor) {
			if (*cursor == '\\' || *cursor == '/') {
				base = cursor + 1;
			}
		}
		std::snprintf(a_module, a_moduleBytes, "%s", base);
		return true;
	}

	constexpr std::size_t kTaskEnqueueLogLimit = 512;
	using CaptureAddTaskFn = void (*)(void*);

	std::atomic<CaptureAddTaskFn> g_previousAddTask{ nullptr };
	std::atomic<CaptureAddTaskFn> g_previousAddUITask{ nullptr };
	std::atomic<bool> g_taskWatchInstalled{ false };
	std::atomic<std::uint32_t> g_taskEnqueueLogCount{ 0 };
	std::atomic<HMODULE> g_skeeModule{ nullptr };
	char g_captureSelfModule[128]{};

	void CaptureLogTaskEnqueue(
		const char* a_api,
		void* a_task,
		const char* a_targetModule,
		const std::uintptr_t a_targetBase,
		const std::uintptr_t a_targetRva)
	{
		PVOID frames[kCaptureStackFrames]{};
		const USHORT frameCount =
			::RtlCaptureStackBackTrace(
				0,
				static_cast<DWORD>(
					kCaptureStackFrames),
				frames,
				nullptr);
		SYSTEMTIME localTime{};
		::GetLocalTime(&localTime);
		char line[kCaptureLineBytes]{};
		int used = std::snprintf(
			line,
			sizeof(line),
			"[%04u-%02u-%02uT%02u:%02u:%02u.%03u] "
			"skee_task_enqueue api=%s tid=%lu task=0x%llX "
			"target_module=\"%s\" target_base=0x%llX "
			"target_rva=0x%llX stack=",
			localTime.wYear,
			localTime.wMonth,
			localTime.wDay,
			localTime.wHour,
			localTime.wMinute,
			localTime.wSecond,
			localTime.wMilliseconds,
			a_api,
			::GetCurrentThreadId(),
			static_cast<unsigned long long>(
				reinterpret_cast<std::uintptr_t>(a_task)),
			a_targetModule,
			static_cast<unsigned long long>(a_targetBase),
			static_cast<unsigned long long>(a_targetRva));
		if (used < 0) {
			return;
		}
		bool hasFrame = false;
		bool skippingSelf = true;
		for (USHORT index = 0; index < frameCount; ++index) {
			char frameModule[256]{};
			std::uintptr_t frameBase = 0;
			const auto frameAddress =
				reinterpret_cast<std::uintptr_t>(
					frames[index]);
			const bool resolved = CaptureModuleShortName(
				frameAddress,
				frameModule,
				sizeof(frameModule),
				frameBase);
			if (skippingSelf && resolved &&
			    g_captureSelfModule[0] != '\0' &&
			    std::strcmp(
				    frameModule,
				    g_captureSelfModule) == 0) {
				continue;
			}
			skippingSelf = false;
			char frameText[384]{};
			if (resolved) {
				std::snprintf(
					frameText,
					sizeof(frameText),
					"%s%s+0x%llX",
					hasFrame ? ", " : "",
					frameModule,
					static_cast<unsigned long long>(
						frameAddress - frameBase));
			} else {
				std::snprintf(
					frameText,
					sizeof(frameText),
					"%s0x%llX",
					hasFrame ? ", " : "",
					static_cast<unsigned long long>(
						frameAddress));
			}
			const auto frameLength =
				std::strlen(frameText);
			if (static_cast<std::size_t>(used) +
				    frameLength + 2 >=
			    sizeof(line)) {
				break;
			}
			std::memcpy(
				line + used,
				frameText,
				frameLength);
			used += static_cast<int>(frameLength);
			hasFrame = true;
		}
		if (!hasFrame) {
			const char* text = "unresolved";
			const auto length = std::strlen(text);
			if (static_cast<std::size_t>(used) +
				    length + 2 <
			    sizeof(line)) {
				std::memcpy(line + used, text, length);
				used += static_cast<int>(length);
			}
		}
		if (static_cast<std::size_t>(used) + 2 <
		    sizeof(line)) {
			line[used++] = '\n';
			line[used] = '\0';
		} else {
			used = static_cast<int>(sizeof(line) - 1);
			line[sizeof(line) - 2] = '\n';
			line[sizeof(line) - 1] = '\0';
		}
		CaptureWriteText(
			line,
			static_cast<std::size_t>(used));
	}

	void CaptureInspectTaskEnqueue(
		const char* a_api,
		void* a_task)
	{
		if (a_task == nullptr) {
			return;
		}
		const auto skeeModule =
			g_skeeModule.load(std::memory_order_acquire);
		if (skeeModule == nullptr) {
			return;
		}
		std::uintptr_t vtable = 0;
		SIZE_T read = 0;
		if (!::ReadProcessMemory(
			    ::GetCurrentProcess(),
			    a_task,
			    &vtable,
			    sizeof(vtable),
			    &read) ||
		    read != sizeof(vtable) || vtable == 0) {
			return;
		}
		HMODULE vtableModule = nullptr;
		if (!::GetModuleHandleExW(
			    GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
				    GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
			    reinterpret_cast<LPCWSTR>(vtable),
			    &vtableModule) ||
		    vtableModule != skeeModule) {
			return;
		}
		std::uintptr_t run = 0;
		read = 0;
		if (!::ReadProcessMemory(
			    ::GetCurrentProcess(),
			    reinterpret_cast<LPCVOID>(vtable),
			    &run,
			    sizeof(run),
			    &read) ||
		    read != sizeof(run) || run == 0) {
			return;
		}
		char module[128]{};
		std::uintptr_t base = 0;
		if (!CaptureModuleShortName(
			    run,
			    module,
			    sizeof(module),
			    base)) {
			return;
		}
		const auto index = g_taskEnqueueLogCount.fetch_add(
			1,
			std::memory_order_acq_rel);
		if (index >= kTaskEnqueueLogLimit) {
			if (index == kTaskEnqueueLogLimit) {
				CaptureWriteLine(
					"=== task enqueue log limit reached ===\n");
			}
			return;
		}
		CaptureLogTaskEnqueue(
			a_api,
			a_task,
			module,
			base,
			run - base);
	}

	void CaptureAddTaskHook(void* a_task)
	{
		CaptureInspectTaskEnqueue("AddTask", a_task);
		const auto previous =
			g_previousAddTask.load(std::memory_order_acquire);
		if (previous != nullptr) {
			previous(a_task);
		}
	}

	void CaptureAddUITaskHook(void* a_task)
	{
		CaptureInspectTaskEnqueue("AddUITask", a_task);
		const auto previous =
			g_previousAddUITask.load(std::memory_order_acquire);
		if (previous != nullptr) {
			previous(a_task);
		}
	}

	void CaptureInstallTaskWatch()
	{
		bool expected = false;
		if (!g_taskWatchInstalled.compare_exchange_strong(
			    expected,
			    true,
			    std::memory_order_acq_rel,
			    std::memory_order_acquire)) {
			return;
		}
		const auto* taskInterface = SKSE::GetTaskInterface();
		if (taskInterface == nullptr) {
			g_taskWatchInstalled.store(
				false,
				std::memory_order_release);
			CaptureWriteLine(
				"=== task enqueue watch unavailable reason=no_task_interface ===\n");
			return;
		}
		auto* raw = reinterpret_cast<SKSE::Impl::SKSETaskInterface*>(
			const_cast<SKSE::TaskInterface*>(taskInterface));
		g_skeeModule.store(
			::GetModuleHandleW(L"skee64.dll"),
			std::memory_order_release);
		if (g_captureSelfModule[0] == '\0') {
			std::uintptr_t selfBase = 0;
			CaptureModuleShortName(
				reinterpret_cast<std::uintptr_t>(
					&CaptureAddTaskHook),
				g_captureSelfModule,
				sizeof(g_captureSelfModule),
				selfBase);
		}
		auto logPrevious = [](const char* a_api, auto a_previous) {
			const auto address =
				reinterpret_cast<std::uintptr_t>(a_previous);
			char module[128]{};
			std::uintptr_t base = 0;
			std::uintptr_t rva = 0;
			if (CaptureModuleShortName(
				    address,
				    module,
				    sizeof(module),
				    base)) {
				rva = address - base;
			}
			CaptureWriteLine(std::format(
				"=== task enqueue watch {} previous={} rva=0x{:X} target=skee64.dll ===\n",
				a_api,
				module[0] != '\0' ? module : "unknown",
				rva));
		};
		bool patched = false;
		if (raw->AddTask != nullptr &&
		    raw->AddTask != &CaptureAddTaskHook) {
			const auto existing = raw->AddTask;
			g_previousAddTask.store(
				existing,
				std::memory_order_release);
			DWORD oldProtect = 0;
			if (::VirtualProtect(
				    &raw->AddTask,
				    sizeof(raw->AddTask),
				    PAGE_READWRITE,
				    &oldProtect)) {
				raw->AddTask = &CaptureAddTaskHook;
				DWORD ignored = 0;
				::VirtualProtect(
					&raw->AddTask,
					sizeof(raw->AddTask),
					oldProtect,
					&ignored);
				patched = true;
				logPrevious("AddTask", existing);
			} else {
				g_previousAddTask.store(
					nullptr,
					std::memory_order_release);
				CaptureWriteLine(
					"=== task enqueue watch AddTask failed reason=virtual_protect ===\n");
			}
		}
		if (raw->AddUITask != nullptr &&
		    raw->AddUITask != &CaptureAddUITaskHook) {
			const auto existing = raw->AddUITask;
			g_previousAddUITask.store(
				existing,
				std::memory_order_release);
			DWORD oldProtect = 0;
			if (::VirtualProtect(
				    &raw->AddUITask,
				    sizeof(raw->AddUITask),
				    PAGE_READWRITE,
				    &oldProtect)) {
				raw->AddUITask = &CaptureAddUITaskHook;
				DWORD ignored = 0;
				::VirtualProtect(
					&raw->AddUITask,
					sizeof(raw->AddUITask),
					oldProtect,
					&ignored);
				patched = true;
				logPrevious("AddUITask", existing);
			} else {
				g_previousAddUITask.store(
					nullptr,
					std::memory_order_release);
				CaptureWriteLine(
					"=== task enqueue watch AddUITask failed reason=virtual_protect ===\n");
			}
		}
		if (!patched) {
			g_taskWatchInstalled.store(
				false,
				std::memory_order_release);
			CaptureWriteLine(
				"=== task enqueue watch unavailable reason=no_patch ===\n");
		}
	}

	std::size_t CaptureWalkStack(
		CONTEXT& a_context,
		PVOID* a_frames,
		const std::size_t a_maxFrames)
	{
		std::size_t count = 0;
		CONTEXT context = a_context;
		while (count < a_maxFrames &&
		       context.Rip != 0) {
			a_frames[count++] =
				reinterpret_cast<PVOID>(
					static_cast<std::uintptr_t>(
						context.Rip));
			DWORD64 imageBase = 0;
			const auto function =
				::RtlLookupFunctionEntry(
					context.Rip,
					&imageBase,
					nullptr);
			if (function != nullptr) {
				PVOID handlerData = nullptr;
				DWORD64 establisherFrame = 0;
				::RtlVirtualUnwind(
					UNW_FLAG_NHANDLER,
					imageBase,
					context.Rip,
					function,
					&context,
					&handlerData,
					&establisherFrame,
					nullptr);
			} else {
				std::uint64_t returnAddress = 0;
				SIZE_T read = 0;
				if (!::ReadProcessMemory(
					    ::GetCurrentProcess(),
					    reinterpret_cast<LPCVOID>(
						    static_cast<
							    std::uintptr_t>(
							    context.Rsp)),
					    &returnAddress,
					    sizeof(returnAddress),
					    &read) ||
				    read != sizeof(returnAddress)) {
					break;
				}
				context.Rip = returnAddress;
				context.Rsp += sizeof(returnAddress);
			}
			if (context.Rip == 0) {
				break;
			}
		}
		return count;
	}

	void CaptureLogSlotWrite(const std::uintptr_t a_newValue)
	{
		auto& pending = g_capturePending;
		char module[1024]{};
		std::uintptr_t moduleBase = 0;
		const bool resolved = CaptureModuleInfo(
			pending.exceptionAddress,
			module,
			sizeof(module),
			moduleBase);
		const std::uintptr_t moduleRva =
			resolved &&
					pending.exceptionAddress >= moduleBase ?
				pending.exceptionAddress - moduleBase :
				0;
		SYSTEMTIME localTime{};
		::GetLocalTime(&localTime);
		char line[kCaptureLineBytes]{};
		int used = std::snprintf(
			line,
			sizeof(line),
			"[%04u-%02u-%02uT%02u:%02u:%02u.%03u] "
			"write_capture tid=%lu shape=\"%s\" "
			"slot=0x%llX old=0x%llX new=0x%llX "
			"fault=0x%llX rip=0x%llX "
			"writer_module=\"%s\" writer_base=0x%llX "
			"writer_rva=0x%llX stack=",
			localTime.wYear,
			localTime.wMonth,
			localTime.wDay,
			localTime.wHour,
			localTime.wMinute,
			localTime.wSecond,
			localTime.wMilliseconds,
			::GetCurrentThreadId(),
			g_captureShape,
			static_cast<unsigned long long>(
				g_captureSlot.load()),
			static_cast<unsigned long long>(
				pending.oldValue),
			static_cast<unsigned long long>(a_newValue),
			static_cast<unsigned long long>(
				pending.faultAddress),
			static_cast<unsigned long long>(
				pending.exceptionAddress),
			module,
			static_cast<unsigned long long>(moduleBase),
			static_cast<unsigned long long>(moduleRva));
		if (used < 0) {
			return;
		}
		for (std::size_t index = 0;
		     index < pending.frameCount;
		     ++index) {
			char frameModule[256]{};
			std::uintptr_t frameBase = 0;
			const auto frameAddress =
				reinterpret_cast<std::uintptr_t>(
					pending.frames[index]);
			const bool frameResolved =
				CaptureModuleShortName(
					frameAddress,
					frameModule,
					sizeof(frameModule),
					frameBase);
			char frameText[384]{};
			if (frameResolved) {
				std::snprintf(
					frameText,
					sizeof(frameText),
					"%s%s+0x%llX",
					index == 0 ? "" : ", ",
					frameModule,
					static_cast<unsigned long long>(
						frameAddress - frameBase));
			} else {
				std::snprintf(
					frameText,
					sizeof(frameText),
					"%s0x%llX",
					index == 0 ? "" : ", ",
					static_cast<unsigned long long>(
						frameAddress));
			}
			const auto frameLength =
				std::strlen(frameText);
			if (static_cast<std::size_t>(used) +
				    frameLength + 2 >=
			    sizeof(line)) {
				break;
			}
			std::memcpy(
				line + used,
				frameText,
				frameLength);
			used += static_cast<int>(frameLength);
		}
		if (static_cast<std::size_t>(used) + 2 <
		    sizeof(line)) {
			line[used++] = '\n';
			line[used] = '\0';
		} else {
			line[sizeof(line) - 2] = '\n';
			line[sizeof(line) - 1] = '\0';
		}
		CaptureWriteLine(line);
		++g_captureEventCount;
	}

	LONG CALLBACK CaptureVectoredHandler(
		PEXCEPTION_POINTERS a_exception)
	{
		if (a_exception == nullptr ||
		    a_exception->ExceptionRecord == nullptr ||
		    a_exception->ContextRecord == nullptr) {
			return EXCEPTION_CONTINUE_SEARCH;
		}
		const auto code =
			a_exception->ExceptionRecord->ExceptionCode;
		if (code == EXCEPTION_SINGLE_STEP) {
			if (!g_capturePending.active) {
				return EXCEPTION_CONTINUE_SEARCH;
			}
			g_capturePending.active = false;
			const auto slot = g_captureSlot.load(
				std::memory_order_acquire);
			std::uintptr_t current = 0;
			if (slot != 0) {
				current = *reinterpret_cast<
					volatile std::uintptr_t*>(
					slot);
			}
			if (g_capturePending.slotHit ||
			    current != g_capturePending.oldValue) {
				CaptureLogSlotWrite(current);
			}
			const auto page = g_capturePage.load(
				std::memory_order_acquire);
			const auto pageSize = g_capturePageSize.load(
				std::memory_order_acquire);
			if (page != 0 && pageSize != 0) {
				DWORD oldProtect = 0;
				const DWORD targetProtect =
					g_captureArmed.load(
						std::memory_order_acquire) ?
						PAGE_READONLY :
						g_captureOldProtect.load(
							std::memory_order_acquire);
				::VirtualProtect(
					reinterpret_cast<void*>(page),
					pageSize,
					targetProtect,
					&oldProtect);
			}
			a_exception->ContextRecord->EFlags &= ~0x100;
			return EXCEPTION_CONTINUE_EXECUTION;
		}
		if (code != EXCEPTION_ACCESS_VIOLATION ||
		    a_exception->ExceptionRecord->NumberParameters < 2 ||
		    a_exception->ExceptionRecord
				    ->ExceptionInformation[0] != 1) {
			return EXCEPTION_CONTINUE_SEARCH;
		}
		if (!g_captureArmed.load(
			    std::memory_order_acquire)) {
			return EXCEPTION_CONTINUE_SEARCH;
		}
		const auto fault =
			static_cast<std::uintptr_t>(
				a_exception->ExceptionRecord
					->ExceptionInformation[1]);
		const auto page = g_capturePage.load(
			std::memory_order_acquire);
		const auto pageSize = g_capturePageSize.load(
			std::memory_order_acquire);
		const auto slot = g_captureSlot.load(
			std::memory_order_acquire);
		if (page == 0 || pageSize == 0 ||
		    fault < page || fault >= page + pageSize) {
			return EXCEPTION_CONTINUE_SEARCH;
		}
		if (g_capturePending.active) {
			return EXCEPTION_CONTINUE_EXECUTION;
		}
		std::memset(
			&g_capturePending,
			0,
			sizeof(g_capturePending));
		g_capturePending.active = true;
		g_capturePending.slotHit =
			slot != 0 && fault >= slot &&
			fault < slot + sizeof(void*);
		g_capturePending.faultAddress = fault;
		g_capturePending.exceptionAddress =
			static_cast<std::uintptr_t>(
				a_exception->ContextRecord->Rip);
		if (slot != 0) {
			g_capturePending.oldValue =
				*reinterpret_cast<
					volatile std::uintptr_t*>(
					slot);
		}
		CONTEXT captureContext =
			*a_exception->ContextRecord;
		g_capturePending.frameCount =
			CaptureWalkStack(
				captureContext,
				g_capturePending.frames,
				kCaptureStackFrames);
		DWORD oldProtect = 0;
		if (!::VirtualProtect(
			    reinterpret_cast<void*>(page),
			    pageSize,
			    PAGE_READWRITE,
			    &oldProtect)) {
			g_capturePending = {};
			g_captureArmed.store(
				false,
				std::memory_order_release);
			return EXCEPTION_CONTINUE_SEARCH;
		}
		a_exception->ContextRecord->EFlags |= 0x100;
		return EXCEPTION_CONTINUE_EXECUTION;
	}

	void CaptureDisarm(const std::string_view a_reason)
	{
		if (!g_captureArmed.exchange(
			    false,
			    std::memory_order_acq_rel)) {
			return;
		}
		const auto page = g_capturePage.load(
			std::memory_order_acquire);
		const auto pageSize = g_capturePageSize.load(
			std::memory_order_acquire);
		const auto oldProtect = g_captureOldProtect.load(
			std::memory_order_acquire);
		if (page != 0 && pageSize != 0) {
			DWORD ignored = 0;
			::VirtualProtect(
				reinterpret_cast<void*>(page),
				pageSize,
				oldProtect,
				&ignored);
		}
		CaptureWriteLine(
			std::format(
				"=== rebuild capture disarmed reason={} writes={} ===\n",
				a_reason,
				g_captureEventCount.load()));
		g_captureSlot.store(0, std::memory_order_release);
		g_capturePage.store(0, std::memory_order_release);
	}

	void CaptureArm(
		const std::uintptr_t a_skinAddress,
		const std::uintptr_t a_partitionAddress,
		const std::string_view a_shapeName)
	{
		if (a_skinAddress == 0) {
			return;
		}
		if (g_captureArmed.load(std::memory_order_acquire)) {
			CaptureWriteLine(
				"capture_arm_ignored reason=already_armed\n");
			return;
		}
		if (g_captureHandler.load(
			    std::memory_order_acquire) == nullptr) {
			const PVOID handler =
				::AddVectoredExceptionHandler(
					1,
					CaptureVectoredHandler);
			if (handler == nullptr) {
				CaptureWriteLine(
					"capture_arm_failed reason=veh_install\n");
				return;
			}
			g_captureHandler.store(
				handler,
				std::memory_order_release);
		}
		auto* skin = reinterpret_cast<RE::NiSkinInstance*>(
			a_skinAddress);
		const auto slot =
			reinterpret_cast<std::uintptr_t>(
				&skin->skinPartition);
		SYSTEM_INFO info{};
		::GetSystemInfo(&info);
		const auto pageSize = info.dwPageSize;
		const auto page = slot & ~(
			static_cast<std::uintptr_t>(pageSize) - 1);
		if (slot + sizeof(void*) >
		    page + pageSize) {
			CaptureWriteLine(
				"capture_arm_failed reason=slot_crosses_page\n");
			return;
		}
		std::snprintf(
			g_captureShape,
			sizeof(g_captureShape),
			"%s",
			std::string{a_shapeName}.c_str());
		g_captureSlot.store(slot, std::memory_order_release);
		g_capturePage.store(page, std::memory_order_release);
		g_capturePageSize.store(
			pageSize,
			std::memory_order_release);
		g_captureArmed.store(true, std::memory_order_release);
		DWORD oldProtect = 0;
		if (!::VirtualProtect(
			    reinterpret_cast<void*>(page),
			    pageSize,
			    PAGE_READONLY,
			    &oldProtect)) {
			g_captureArmed.store(
				false,
				std::memory_order_release);
			CaptureWriteLine(
				"capture_arm_failed reason=virtual_protect\n");
			return;
		}
		g_captureOldProtect.store(
			oldProtect,
			std::memory_order_release);
		CaptureWriteLine(
			std::format(
				"=== rebuild capture armed shape=\"{}\" skin=0x{:X} partition=0x{:X} slot=0x{:X} page=0x{:X} page_size={} ===\n",
				a_shapeName,
				a_skinAddress,
				a_partitionAddress,
				slot,
				page,
				pageSize));
	}
}

namespace CosAdaptive::AutoFitDiagnostics
{
	auto Start(
		const std::filesystem::path& a_logPath,
		StartMetadata a_metadata,
		Observation a_baseline,
		TickPoster a_tickPoster) -> bool
	{
		auto& state = GetState();
		Stop("replaced_by_new_session");

		std::error_code error;
		std::filesystem::create_directories(
			a_logPath.parent_path(),
			error);
		if (!CaptureOpenFile(
			    a_logPath.parent_path() /
			    "auto-fit-rebuild-capture.log")) {
			logger::warn(
				"[AutoFitDiagnostics] could not open rebuild capture log");
		}
		CaptureInstallTaskWatch();
		std::ofstream log{
			a_logPath,
			std::ios::app
		};
		if (!log.is_open()) {
			logger::warn(
				"[AutoFitDiagnostics] could not open '{}'",
				a_logPath.string());
			return false;
		}

		std::scoped_lock lock{ state.mutex };
		state.log = std::move(log);
		state.active = true;
		state.inFlight = false;
		state.sessionId++;
		state.sampleCount = 0;
		state.eventSequence = 0;
		state.started = std::chrono::steady_clock::now();
		state.metadata = std::move(a_metadata);
		state.baseline = a_baseline;
		state.previous = std::move(a_baseline);
		state.tickPoster = std::move(a_tickPoster);
		state.events.clear();
		state.changes.clear();
		state.changeIntervals.clear();
		state.lastAnyChangeSeconds.reset();
		state.lastGeometryChangeSeconds.reset();
		state.firstChangeSeconds.reset();
		state.firstFitLossSeconds.reset();
		state.geometryChangeCount = 0;
		state.stopReason.clear();
		state.accumulated = {};

		WriteLine(
			state,
			{
				{ "type", "session_start" },
				{ "sessionId", state.sessionId },
				{ "triggerKind", state.metadata.triggerKind },
				{ "resultSource", state.metadata.resultSource },
				{
					"shapeFitStrength",
					state.metadata.shapeFitStrength
				},
				{
					"bodyMorphVersion",
					state.metadata.bodymorphVersion
				},
				{
					"v5CallbackRegistered",
					state.metadata.v5CallbackRegistered
				},
				{ "note", state.metadata.note },
				{ "baselineInitialized", true },
				{ "samplingCadenceHz", 1 },
				{ "durationLimitSeconds", 120 },
				{
					"baseline",
					ObservationJson(
						state.baseline,
						0,
						0.0)
				}
			});

		const auto sessionId = state.sessionId;
		state.timer = std::thread([sessionId]() {
			auto& timerState = GetState();
			while (true) {
				TickPoster poster;
				std::uint64_t activeSession = 0;
				{
					std::unique_lock timerLock{
						timerState.mutex
					};
					if (!timerState.active ||
					    timerState.sessionId !=
						    sessionId) {
						return;
					}
					timerState.cv.wait_for(
						timerLock,
						kPollInterval);
					if (!timerState.active ||
					    timerState.sessionId !=
						    sessionId) {
						return;
					}
					const auto now =
						std::chrono::steady_clock::now();
					const auto elapsed =
						now -
						timerState.started;
					if (elapsed >= kHardDuration) {
						timerState.active = false;
						timerState.stopReason =
							"timeout_120s";
						timerState.inFlight = false;
						WriteSummaryLocked(
							timerState,
							"timeout_120s");
						return;
					}
					if (timerState.inFlight ||
					    !timerState.tickPoster) {
						continue;
					}
					timerState.inFlight = true;
					poster = timerState.tickPoster;
					activeSession =
						timerState.sessionId;
				}

				bool posted = false;
				try {
					posted = poster(activeSession);
				} catch (...) {
					posted = false;
				}
				if (!posted) {
					std::scoped_lock timerLock{
						timerState.mutex
					};
					if (timerState.sessionId ==
					    activeSession) {
						timerState.inFlight = false;
					}
				}
			}
		});
		return true;
	}

	auto Matches(
		const std::string_view a_profileId,
		const std::string_view a_stockingKey,
		const std::string_view a_shoeKey) -> bool
	{
		auto& state = GetState();
		std::scoped_lock lock{ state.mutex };
		return state.active &&
		       state.baseline.profileId ==
			       a_profileId &&
		       state.baseline.stockingKey ==
			       a_stockingKey &&
		       state.baseline.shoeKey ==
			       a_shoeKey;
	}

	auto IsActive() -> bool
	{
		auto& state = GetState();
		std::scoped_lock lock{ state.mutex };
		return state.active;
	}

	auto SessionId() -> std::uint64_t
	{
		auto& state = GetState();
		std::scoped_lock lock{ state.mutex };
		return state.active ?
			state.sessionId :
			0ULL;
	}

	void Submit(
		const std::uint64_t a_sessionId,
		Observation a_observation)
	{
		auto& state = GetState();
		bool finished = false;
		bool transitioned = false;
		{
			std::scoped_lock lock{ state.mutex };
			if (!state.active ||
			    state.sessionId != a_sessionId) {
				return;
			}
			state.inFlight = false;
			state.sampleCount++;
			const auto elapsed = std::chrono::duration<double>(
				std::chrono::steady_clock::now() -
				state.started)
									 .count();
			const auto transition =
				Classify(
					state.baseline,
					state.previous,
					a_observation);
			transitioned = transition.any;
			state.accumulated.morphChanged =
				state.accumulated.morphChanged ||
				transition.morphChanged;
			state.accumulated.geometryReplaced =
				state.accumulated.geometryReplaced ||
				transition.geometryReplaced;
			state.accumulated.skinReplaced =
				state.accumulated.skinReplaced ||
				transition.skinReplaced;
			state.accumulated.partitionReplaced =
				state.accumulated
						.partitionReplaced ||
				transition.partitionReplaced;
			state.accumulated.topologyChanged =
				state.accumulated.topologyChanged ||
				transition.topologyChanged;
			state.accumulated.inPlaceVertexChange =
				state.accumulated
						.inPlaceVertexChange ||
				transition.inPlaceVertexChange;
			state.accumulated.fitLost =
				state.accumulated.fitLost ||
				transition.fitLost;
			state.accumulated.maskApplicationLost =
				state.accumulated
						.maskApplicationLost ||
				transition.maskApplicationLost;
			state.accumulated.maskStale =
				state.accumulated.maskStale ||
				transition.maskStale;
			state.accumulated.subdivisionInvalid =
				state.accumulated
						.subdivisionInvalid ||
				transition.subdivisionInvalid;

			if (transitioned) {
				const auto classification =
					ClassificationString(transition);
				ChangeRecord change;
				change.elapsedSeconds = elapsed;
				change.classification =
					classification;
				if (state.lastAnyChangeSeconds.has_value()) {
					change.intervalSincePreviousAnyChangeSeconds =
						elapsed -
						*state.lastAnyChangeSeconds;
				}
				for (const auto& event : state.events) {
					if (std::abs(
						    event.elapsedSeconds -
						    elapsed) <= 2.0) {
						change.coincidentEvents
							.push_back(event);
					}
				}
				if (transition.geometryReplaced ||
				    transition.skinReplaced ||
				    transition.partitionReplaced ||
				    transition.topologyChanged ||
				    transition.inPlaceVertexChange) {
					++state.geometryChangeCount;
					if (state.lastGeometryChangeSeconds
							    .has_value()) {
						const auto interval =
							elapsed -
							*state
								 .lastGeometryChangeSeconds;
						state.changeIntervals
							.push_back(interval);
						change
							.intervalSincePreviousGeometryChangeSeconds =
							interval;
					}
					state
						.lastGeometryChangeSeconds =
						elapsed;
					if (!state.firstChangeSeconds
							 .has_value()) {
						state.firstChangeSeconds =
							elapsed;
					}
				}
				state.lastAnyChangeSeconds = elapsed;
				state.changes.push_back(change);
				if (transition.fitLost &&
				    !state.firstFitLossSeconds.has_value()) {
					state.firstFitLossSeconds = elapsed;
				}
				WriteLine(
					state,
					{
						{ "type", "change" },
						{
							"elapsedSeconds",
							elapsed
						},
						{
							"sample",
							state.sampleCount
						},
						{
							"classification",
							classification
						},
						{
							"intervalSincePreviousAnyChangeSeconds",
							change
									.intervalSincePreviousAnyChangeSeconds
									.has_value() ?
								json(*change
										  .intervalSincePreviousAnyChangeSeconds) :
								json(nullptr)
						},
						{
							"intervalSincePreviousGeometryChangeSeconds",
							change
									.intervalSincePreviousGeometryChangeSeconds
									.has_value() ?
								json(*change
										  .intervalSincePreviousGeometryChangeSeconds) :
								json(nullptr)
						},
						{
							"coincidentPluginEvents",
							[&]() {
								json events = json::array();
								for (const auto& event :
								     change.coincidentEvents) {
									events.push_back({
										{
											"sequence",
											event.sequence
										},
										{
											"elapsedSeconds",
											event.elapsedSeconds
										},
										{
											"event",
											EventName(
												event.event)
										},
										{
											"detail",
											event.detail
										}
									});
								}
								return events;
							}()
						},
						{
							"before",
							ObservationJson(
								state.previous,
								state.sampleCount - 1,
								elapsed)
						},
						{
							"after",
							ObservationJson(
								a_observation,
								state
									.sampleCount,
								elapsed)
						}
					});
			}
			state.previous = std::move(a_observation);
			if (state.firstFitLossSeconds.has_value()) {
				state.active = false;
				state.stopReason = "first_fit_loss";
				WriteSummaryLocked(
					state,
					"first_fit_loss");
				finished = true;
			} else if (state.changeIntervals.size() >= 3) {
				state.active = false;
				state.stopReason =
					"three_inter_change_intervals";
				WriteSummaryLocked(
					state,
					"three_inter_change_intervals");
				finished = true;
			}
		}
		if (transitioned) {
			state.cv.notify_all();
		}
		if (finished) {
			JoinFinishedThread(state);
		} else if (!IsActive()) {
			state.cv.notify_all();
			JoinFinishedThread(state);
		}
	}

	void Event(
		const PluginEvent a_event,
		const std::string_view a_detail)
	{
		auto& state = GetState();
		std::scoped_lock lock{ state.mutex };
		if (!state.active) {
			return;
		}
		const auto elapsed = std::chrono::duration<double>(
			std::chrono::steady_clock::now() -
			state.started)
								 .count();
		EventRecord record{
			++state.eventSequence,
			elapsed,
			a_event,
			std::string{ a_detail }
		};
		state.events.push_back(record);
		if (state.events.size() > 256) {
			state.events.erase(
				state.events.begin());
		}
		WriteLine(
			state,
			{
				{ "type", "plugin_event" },
				{ "sequence", record.sequence },
				{ "elapsedSeconds", record.elapsedSeconds },
				{ "event", EventName(record.event) },
				{ "detail", record.detail }
			});
	}

	void Stop(const std::string_view a_reason)
	{
		CaptureDisarm(a_reason);
		auto& state = GetState();
		{
			std::scoped_lock lock{ state.mutex };
			if (!state.active) {
				// Release the mutex before joining: the timer thread may
				// still need it to observe the stop state and return.
			} else {
				state.active = false;
				state.inFlight = false;
				state.stopReason = std::string{ a_reason };
				WriteSummaryLocked(state, state.stopReason.c_str());
			}
		}
		state.cv.notify_all();
		JoinFinishedThread(state);
	}

	void WatchPartition(
		const std::uintptr_t a_skinAddress,
		const std::uintptr_t a_partitionAddress,
		const std::string_view a_shapeName)
	{
		CaptureArm(
			a_skinAddress,
			a_partitionAddress,
			a_shapeName);
	}
}

#endif
