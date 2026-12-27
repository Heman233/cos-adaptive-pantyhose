#pragma once

#include <cstdint>

namespace CosAdaptive::Clipping
{
	enum class StockingMeshBaseCommitMode : std::uint8_t
	{
		immediate,
		deferred
	};

	enum class DeferredStockingMeshBasePhase : std::uint8_t
	{
		staged,
		activated
	};

	enum class DeferredStockingMeshBaseRequest : std::uint8_t
	{
		activate,
		commit,
		rollback
	};

	enum class DeferredStockingMeshBaseDecision : std::uint8_t
	{
		invalid,
		activateRefreshed,
		commitRefreshed,
		rollbackOriginal
	};

	enum class ManualPristineRecoveryDecision : std::uint8_t
	{
		restore,
		ownershipIncomplete,
		skinIdentityMismatch,
		layoutMismatch
	};

	[[nodiscard]] constexpr ManualPristineRecoveryDecision
	ResolveManualPristineRecovery(
		const bool a_ownershipComplete,
		const bool a_skinIdentityMatches,
		const bool a_exactPristinePartition,
		const bool a_layoutCompatible) noexcept
	{
		if (!a_ownershipComplete)
		{
			return ManualPristineRecoveryDecision::
				ownershipIncomplete;
		}
		if (!a_skinIdentityMatches)
		{
			return ManualPristineRecoveryDecision::
				skinIdentityMismatch;
		}
		if (!a_exactPristinePartition &&
		    !a_layoutCompatible)
		{
			return ManualPristineRecoveryDecision::layoutMismatch;
		}
		return ManualPristineRecoveryDecision::restore;
	}

	[[nodiscard]] constexpr bool
	CanAcceptKnownMorphRebuildForDeferredActivation(
		const DeferredStockingMeshBasePhase a_phase,
		const bool a_geometryIdentityMatches,
		const bool a_skinIdentityMatches,
		const bool a_layoutCompatible,
		const bool a_knownMorphRebuild) noexcept
	{
		return a_phase ==
		           DeferredStockingMeshBasePhase::staged &&
		       a_geometryIdentityMatches &&
		       a_skinIdentityMatches &&
		       a_layoutCompatible &&
		       a_knownMorphRebuild;
	}

	[[nodiscard]] constexpr bool
	CanAcceptKnownMorphRebuildForDeferredRollback(
		const DeferredStockingMeshBasePhase a_phase,
		const bool a_geometryIdentityMatches,
		const bool a_skinIdentityMatches,
		const bool a_layoutCompatible,
		const bool a_knownMorphRebuild) noexcept
	{
		return (a_phase ==
		            DeferredStockingMeshBasePhase::staged ||
		        a_phase ==
		            DeferredStockingMeshBasePhase::activated) &&
		       a_geometryIdentityMatches &&
		       a_skinIdentityMatches &&
		       a_layoutCompatible &&
		       a_knownMorphRebuild;
	}

	[[nodiscard]] constexpr auto ResolveDeferredStockingMeshBaseDecision(
		const DeferredStockingMeshBaseRequest a_request,
		const DeferredStockingMeshBasePhase a_phase,
		const std::uintptr_t a_current,
		const std::uintptr_t a_staged,
		const std::uintptr_t a_refreshedBase,
		const std::uintptr_t a_rollbackOriginal) noexcept
		-> DeferredStockingMeshBaseDecision
	{
		if (a_rollbackOriginal == 0)
		{
			return DeferredStockingMeshBaseDecision::invalid;
		}
		switch (a_request)
		{
		case DeferredStockingMeshBaseRequest::activate:
			if (a_phase ==
			        DeferredStockingMeshBasePhase::staged &&
			    a_current != 0 &&
			    a_current == a_staged &&
			    a_refreshedBase != 0)
			{
				return DeferredStockingMeshBaseDecision::
					activateRefreshed;
			}
			return DeferredStockingMeshBaseDecision::invalid;
		case DeferredStockingMeshBaseRequest::commit:
			if (a_phase ==
			        DeferredStockingMeshBasePhase::activated &&
			    a_refreshedBase != 0)
			{
				return DeferredStockingMeshBaseDecision::
					commitRefreshed;
			}
			return DeferredStockingMeshBaseDecision::invalid;
		case DeferredStockingMeshBaseRequest::rollback:
			if (a_current == a_rollbackOriginal)
			{
				return DeferredStockingMeshBaseDecision::
					rollbackOriginal;
			}
			if (a_phase ==
			        DeferredStockingMeshBasePhase::staged &&
			    a_staged != 0 &&
			    a_current == a_staged)
			{
				return DeferredStockingMeshBaseDecision::
					rollbackOriginal;
			}
			if (a_phase ==
			        DeferredStockingMeshBasePhase::activated &&
			    a_refreshedBase != 0 &&
			    a_current == a_refreshedBase)
			{
				return DeferredStockingMeshBaseDecision::
					rollbackOriginal;
			}
			return DeferredStockingMeshBaseDecision::invalid;
		}
		return DeferredStockingMeshBaseDecision::invalid;
	}
}
