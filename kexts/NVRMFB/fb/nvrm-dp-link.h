/*
 * SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
 */
#pragma once

inline unsigned long long nvrmUhbrPayloadBps(unsigned lanes, unsigned rate)
{
    if (lanes != 1 && lanes != 2 && lanes != 4) return 0;
    if (rate != 1000 && rate != 1350 && rate != 2000) return 0;
    // Use a conservative payload fraction for 128b/132b coding and link overhead.
    return 9670000ull * lanes * rate;
}

inline unsigned long long nvrmDpHdrPixelClock(unsigned long long uhbrPayload)
{
    // Keep the existing HBR2 budget for non-UHBR and unknown links.
    return uhbrPayload ? uhbrPayload / 30 : 576000000ull;
}
