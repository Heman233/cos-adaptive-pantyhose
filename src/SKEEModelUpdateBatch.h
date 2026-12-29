/*
 * Adjustable Pantyhose
 * Copyright (C) 2026 Cos Adaptive Pantyhose contributors
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program. If not, see <https://www.gnu.org/licenses/>.
 */

#pragma once

#include <cstdint>

namespace CosAdaptive {

enum class SKEEPendingModelUpdateAction
{
    kCaptureFlatReference,
    kRefreshCanvas,
    kContinueAutoCalibration,
    kRequestRuntimeEvaluation,
};

struct SKEEPendingModelUpdate
{
    bool refreshCanvasAfterMorph{};
    bool requestRuntimeAfterMorph{};
    bool reapplySavedShapeFitAfterMorph{};
    std::uint64_t autoCalibrationTransaction{};
    std::uint64_t autoCalibrationFlatCaptureRequest{};

    void Merge(
        const bool a_refreshCanvasAfterMorph,
        const bool a_requestRuntimeAfterMorph,
        const std::uint64_t a_autoCalibrationTransaction,
        const bool a_reapplySavedShapeFitAfterMorph = false,
        const std::uint64_t a_autoCalibrationFlatCaptureRequest = 0) noexcept
    {
        refreshCanvasAfterMorph =
            refreshCanvasAfterMorph || a_refreshCanvasAfterMorph;
        requestRuntimeAfterMorph =
            requestRuntimeAfterMorph || a_requestRuntimeAfterMorph;
        reapplySavedShapeFitAfterMorph =
            reapplySavedShapeFitAfterMorph ||
            a_reapplySavedShapeFitAfterMorph;
        if (a_autoCalibrationTransaction != 0)
        {
            autoCalibrationTransaction =
                a_autoCalibrationTransaction;
        }
        if (a_autoCalibrationFlatCaptureRequest != 0)
        {
            autoCalibrationFlatCaptureRequest =
                a_autoCalibrationFlatCaptureRequest;
        }
    }
};

template <class Handler>
void VisitPendingModelUpdateActions(
    const SKEEPendingModelUpdate& a_pending,
    Handler&& a_handler)
{
    if (a_pending.autoCalibrationFlatCaptureRequest != 0)
    {
        a_handler(
            SKEEPendingModelUpdateAction::
                kCaptureFlatReference);
    }
    if (a_pending.refreshCanvasAfterMorph)
    {
        a_handler(
            SKEEPendingModelUpdateAction::
                kRefreshCanvas);
    }
    if (a_pending.autoCalibrationTransaction != 0)
    {
        a_handler(
            SKEEPendingModelUpdateAction::
                kContinueAutoCalibration);
    }
    if (a_pending.requestRuntimeAfterMorph)
    {
        a_handler(
            SKEEPendingModelUpdateAction::
                kRequestRuntimeEvaluation);
    }
}

}  // namespace CosAdaptive
