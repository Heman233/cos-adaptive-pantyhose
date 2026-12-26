#include "UnknownShoeClipping/ClipPlanner.h"
#include "UnknownShoeShapeFit/ShapeFitPlanner.h"

#include <nlohmann/json.hpp>

#include <array>
#include <cstdint>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

namespace
{
	using Json = nlohmann::json;
	using CosAdaptive::Clipping::MeshView;
	using CosAdaptive::Clipping::PlannerConfig;
	using CosAdaptive::Clipping::Vec3;
	using CosAdaptive::ShapeFit::ShapeFitConfig;
	using CosAdaptive::ShapeFit::ShapeFitResult;
	using CosAdaptive::ShapeFit::WeightedFootView;

	struct OwnedMesh
	{
		std::vector<Vec3> vertices;
		std::vector<Vec3> normals;
		std::vector<std::array<std::uint32_t, 3>> triangles;
		std::vector<std::uint8_t> eligible;

		MeshView View() const
		{
			return {
				.vertices = vertices,
				.normals = normals,
				.triangles = triangles,
				.eligibleVertices = eligible
			};
		}
	};

	Vec3 ParseVec3(const Json& a_value)
	{
		if (!a_value.is_array() || a_value.size() != 3)
		{
			throw std::runtime_error("expected a three-number vector");
		}
		return {
			a_value.at(0).get<float>(),
			a_value.at(1).get<float>(),
			a_value.at(2).get<float>()
		};
	}

	std::vector<Vec3> ParseVectors(const Json& a_value)
	{
		std::vector<Vec3> result;
		result.reserve(a_value.size());
		for (const auto& entry : a_value)
		{
			result.push_back(ParseVec3(entry));
		}
		return result;
	}

	std::vector<std::array<std::uint32_t, 3>> ParseTriangles(const Json& a_value)
	{
		std::vector<std::array<std::uint32_t, 3>> result;
		result.reserve(a_value.size());
		for (const auto& entry : a_value)
		{
			if (!entry.is_array() || entry.size() != 3)
			{
				throw std::runtime_error("expected a three-index triangle");
			}
			result.push_back({
				entry.at(0).get<std::uint32_t>(),
				entry.at(1).get<std::uint32_t>(),
				entry.at(2).get<std::uint32_t>()
			});
		}
		return result;
	}

	std::vector<std::uint8_t> ParseEligible(const Json& a_value)
	{
		std::vector<std::uint8_t> result;
		result.reserve(a_value.size());
		for (const auto& entry : a_value)
		{
			result.push_back(entry.get<bool>() ? 1 : 0);
		}
		return result;
	}

	OwnedMesh ParseStocking(const Json& a_value)
	{
		OwnedMesh result;
		result.vertices = ParseVectors(a_value.at("vertices"));
		result.normals = ParseVectors(a_value.at("normals"));
		result.triangles = ParseTriangles(a_value.at("triangles"));
		if (a_value.contains("eligible"))
		{
			result.eligible = ParseEligible(a_value.at("eligible"));
		}
		return result;
	}

	OwnedMesh ParseShoe(const Json& a_value)
	{
		OwnedMesh result;
		result.vertices = ParseVectors(a_value.at("vertices"));
		result.triangles = ParseTriangles(a_value.at("triangles"));
		return result;
	}

	PlannerConfig ParseConfig(const Json& a_value)
	{
		PlannerConfig config;
		if (!a_value.is_object())
		{
			return config;
		}
		config.surfaceEnabled =
			a_value.value("surfaceEnabled", config.surfaceEnabled);
		config.toeEnabled =
			a_value.value("toeEnabled", config.toeEnabled);
		config.maxCoverDistance =
			a_value.value("maxCoverDistance", config.maxCoverDistance);
		config.cellSize = a_value.value("cellSize", config.cellSize);
		config.minimumNormalAlignment =
			a_value.value("minimumNormalAlignment", config.minimumNormalAlignment);
		config.shoeBoundaryRings =
			a_value.value("shoeBoundaryRings", config.shoeBoundaryRings);
		config.stockingEdgeRings =
			a_value.value("stockingEdgeRings", config.stockingEdgeRings);
		config.maxHiddenTriangleFraction =
			a_value.value(
				"maxHiddenTriangleFraction",
				config.maxHiddenTriangleFraction);
		config.toeRegionDepth =
			a_value.value("toeRegionDepth", config.toeRegionDepth);
		config.toeCoverDistance =
			a_value.value("toeCoverDistance", config.toeCoverDistance);
		config.toeMinimumNormalAlignment =
			a_value.value(
				"toeMinimumNormalAlignment",
				config.toeMinimumNormalAlignment);
		config.relaxToeBoundary =
			a_value.value("relaxToeBoundary", config.relaxToeBoundary);
		config.toeOverflowDistance =
			a_value.value("toeOverflowDistance", config.toeOverflowDistance);
		config.toeOverflowMargin =
			a_value.value("toeOverflowMargin", config.toeOverflowMargin);
		config.toeOverflowRings =
			a_value.value("toeOverflowRings", config.toeOverflowRings);
		config.envelopeOverflowMargin =
			a_value.value(
				"envelopeOverflowMargin",
				config.envelopeOverflowMargin);
		config.envelopeVerticalMargin =
			a_value.value(
				"envelopeVerticalMargin",
				config.envelopeVerticalMargin);
		config.envelopeOverflowRings =
			a_value.value(
				"envelopeOverflowRings",
				config.envelopeOverflowRings);
		config.surfaceOverflowDistance =
			a_value.value(
				"surfaceOverflowDistance",
				config.surfaceOverflowDistance);
		config.surfaceOverflowRings =
			a_value.value(
				"surfaceOverflowRings",
				config.surfaceOverflowRings);
		config.islandCleanupDistance =
			a_value.value(
				"islandCleanupDistance",
				config.islandCleanupDistance);
		config.maxIslandCleanupTriangles =
			a_value.value(
				"maxIslandCleanupTriangles",
				config.maxIslandCleanupTriangles);
		return config;
	}

	std::vector<float> ParseFloats(const Json& a_value)
	{
		if (!a_value.is_array())
		{
			throw std::runtime_error("expected an array of numbers");
		}
		std::vector<float> result;
		result.reserve(a_value.size());
		for (const auto& entry : a_value)
		{
			result.push_back(entry.get<float>());
		}
		return result;
	}

	struct WeightedFootInput
	{
		OwnedMesh mesh;
		std::vector<float> footWeights;
		std::vector<float> toeWeights;

		[[nodiscard]] WeightedFootView View() const
		{
			return {
				.vertices = mesh.vertices,
				.triangles = mesh.triangles,
				.footWeights = footWeights,
				.toeWeights = toeWeights
			};
		}
	};

	WeightedFootInput ParseWeightedFoot(const Json& a_value)
	{
		return {
			.mesh = ParseShoe(a_value),
			.footWeights = ParseFloats(a_value.at("footWeights")),
			.toeWeights = ParseFloats(a_value.at("toeWeights"))
		};
	}

	ShapeFitConfig ParseShapeFitConfig(const Json& a_value)
	{
		ShapeFitConfig config;
		config.strength = a_value.value("strength", config.strength);
		config.maxBindDistance =
			a_value.value("maxBindDistance", config.maxBindDistance);
		config.gridCellSize =
			a_value.value("gridCellSize", config.gridCellSize);
		config.targetClearance =
			a_value.value("targetClearance", config.targetClearance);
		config.maxPush = a_value.value("maxPush", config.maxPush);
		config.maxPull = a_value.value("maxPull", config.maxPull);
		config.ankleFadeStart =
			a_value.value("ankleFadeStart", config.ankleFadeStart);
		config.ankleFadeEnd =
			a_value.value("ankleFadeEnd", config.ankleFadeEnd);
		config.minimumNormalDot =
			a_value.value("minimumNormalDot", config.minimumNormalDot);
		config.maximumEdgeStretch =
			a_value.value("maximumEdgeStretch", config.maximumEdgeStretch);
		config.smoothingIterations =
			a_value.value(
				"smoothingIterations",
				config.smoothingIterations);
		return config;
	}

	Json ToJson(const ShapeFitResult& a_result)
	{
		return {
			{
				"status",
				CosAdaptive::ShapeFit::StatusName(a_result.status)
			},
			{ "reason", a_result.reason },
			{
				"stats",
				{
					{ "boundVertices", a_result.stats.boundVertices },
					{ "movedVertices", a_result.stats.movedVertices },
					{ "clearanceFixes", a_result.stats.clearanceFixes },
					{
						"localFallbackVertices",
						a_result.stats.localFallbackVertices
					},
					{ "flippedTriangles", a_result.stats.flippedTriangles },
					{
						"minimumEdgeRatio",
						a_result.stats.minimumEdgeRatio
					},
					{
						"maximumEdgeRatio",
						a_result.stats.maximumEdgeRatio
					},
					{ "maxPushObserved", a_result.stats.maxPushObserved },
					{ "maxPullObserved", a_result.stats.maxPullObserved }
				}
			}
		};
	}

	Json ToJson(const PlannerConfig& a_config)
	{
		return {
			{ "surfaceEnabled", a_config.surfaceEnabled },
			{ "toeEnabled", a_config.toeEnabled },
			{ "maxCoverDistance", a_config.maxCoverDistance },
			{ "cellSize", a_config.cellSize },
			{ "minimumNormalAlignment", a_config.minimumNormalAlignment },
			{ "shoeBoundaryRings", a_config.shoeBoundaryRings },
			{ "stockingEdgeRings", a_config.stockingEdgeRings },
			{ "maxHiddenTriangleFraction", a_config.maxHiddenTriangleFraction },
			{ "toeRegionDepth", a_config.toeRegionDepth },
			{ "toeCoverDistance", a_config.toeCoverDistance },
			{ "toeMinimumNormalAlignment", a_config.toeMinimumNormalAlignment },
			{ "relaxToeBoundary", a_config.relaxToeBoundary },
			{ "toeOverflowDistance", a_config.toeOverflowDistance },
			{ "toeOverflowMargin", a_config.toeOverflowMargin },
			{ "toeOverflowRings", a_config.toeOverflowRings },
			{ "envelopeOverflowMargin", a_config.envelopeOverflowMargin },
			{ "envelopeVerticalMargin", a_config.envelopeVerticalMargin },
			{ "envelopeOverflowRings", a_config.envelopeOverflowRings },
			{ "surfaceOverflowDistance", a_config.surfaceOverflowDistance },
			{ "surfaceOverflowRings", a_config.surfaceOverflowRings },
			{ "islandCleanupDistance", a_config.islandCleanupDistance },
			{ "maxIslandCleanupTriangles", a_config.maxIslandCleanupTriangles }
		};
	}

	Json ToJson(
		const CosAdaptive::Clipping::PlanResult& a_result,
		const PlannerConfig& a_config)
	{
		return {
			{ "status", CosAdaptive::Clipping::StatusName(a_result.status) },
			{ "reason", a_result.reason },
			{ "config", ToJson(a_config) },
			{
				"stats",
				{
					{ "inputVertices", a_result.stats.inputVertices },
					{ "inputTriangles", a_result.stats.inputTriangles },
					{ "eligibleVertices", a_result.stats.eligibleVertices },
					{ "coveredVertices", a_result.stats.coveredVertices },
					{ "safeCoveredVertices", a_result.stats.safeCoveredVertices },
					{ "eligibleTriangles", a_result.stats.eligibleTriangles },
					{ "shoeTriangles", a_result.stats.shoeTriangles },
					{ "protectedShoeTriangles", a_result.stats.protectedShoeTriangles },
					{ "toeExtendedVertices", a_result.stats.toeExtendedVertices },
					{ "envelopeExtendedVertices", a_result.stats.envelopeExtendedVertices },
					{ "surfaceExtendedVertices", a_result.stats.surfaceExtendedVertices },
					{ "surfaceDirectVertices", a_result.stats.surfaceDirectVertices },
					{ "surfaceEdgeVertices", a_result.stats.surfaceEdgeVertices },
					{ "surfaceDirectTriangles", a_result.stats.surfaceDirectTriangles },
					{ "surfaceEdgeTriangles", a_result.stats.surfaceEdgeTriangles },
					{ "toeDirectVertices", a_result.stats.toeDirectVertices },
					{ "toeEdgeVertices", a_result.stats.toeEdgeVertices },
					{ "toeDirectTriangles", a_result.stats.toeDirectTriangles },
					{ "toeEdgeTriangles", a_result.stats.toeEdgeTriangles },
					{ "islandCleanupVertices", a_result.stats.islandCleanupVertices },
					{ "islandCleanupTriangles", a_result.stats.islandCleanupTriangles },
					{ "hiddenTriangles", a_result.hiddenTriangles.size() },
					{ "culledIndices", a_result.culledIndices.size() }
				}
			},
			{ "hiddenTriangleIndices", a_result.hiddenTriangles }
		};
	}
}

int main(const int a_argc, const char* const* a_argv)
{
	try
	{
		if (a_argc != 3)
		{
			std::cerr << "usage: cos_clipping_planner_probe <input.json> <output.json>\n";
			return 2;
		}
		std::ifstream input(a_argv[1]);
		if (!input)
		{
			throw std::runtime_error("unable to open input JSON");
		}
		Json root;
		input >> root;
		Json output;
		if (root.value("mode", std::string{}) ==
		    "reference_shape_transfer")
		{
			const auto current = ParseStocking(root.at("current"));
			const auto flat = ParseStocking(root.at("flat"));
			const auto source = ParseWeightedFoot(root.at("source"));
			const auto target = ParseWeightedFoot(root.at("target"));
			const auto stockingFoot =
				ParseFloats(root.at("stockingFootWeights"));
			const auto stockingToe =
				ParseFloats(root.at("stockingToeWeights"));
			const auto config =
				ParseShapeFitConfig(root.at("config"));
			output = ToJson(
				CosAdaptive::ShapeFit::PlanReferenceShapeTransfer(
					current.View(),
					flat.View(),
					stockingFoot,
					stockingToe,
					source.View(),
					target.View(),
					config));
		}
		else
		{
		const auto stocking = ParseStocking(root.at("stocking"));
		const auto shoe = ParseShoe(root.at("shoe"));
		const auto config = root.contains("config") ?
			ParseConfig(root.at("config")) :
			PlannerConfig{};
		const auto result =
			CosAdaptive::Clipping::PlanClipping(stocking.View(), shoe.View(), config);
		output = ToJson(result, config);
		}
		std::ofstream destination(a_argv[2]);
		if (!destination)
		{
			throw std::runtime_error("unable to open output JSON");
		}
		destination << output.dump(2) << '\n';
		std::cout << output.dump() << '\n';
		return 0;
	}
	catch (const std::exception& a_error)
	{
		std::cerr << "clipping planner probe failed: " << a_error.what() << '\n';
		return 1;
	}
}
