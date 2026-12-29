#pragma once
#include "CoreMinimal.h"
#include "OneLaneGate.h"

namespace OneLane
{
    // Inputs are indices of the ready fronts in registration order. Missing means not ready.
    // While a batch drains, a ready opposing front can close admissions but cannot enter.
    inline int32 Pick(EOneLaneDirection Last, int32 InFlight, int32 Consecutive,
                      int32 Limit, int32 Fwd, int32 Rev)
    {
        using Way = EOneLaneDirection;
        if(Last==Way::None)
        {
            if(InFlight>0) return INDEX_NONE;
            if(Fwd==INDEX_NONE) return Rev;
            return Rev==INDEX_NONE ? Fwd : FMath::Min(Fwd,Rev);
        }
        const int32 Same=Last==Way::Forward ? Fwd : Rev;
        const int32 Other=Last==Way::Forward ? Rev : Fwd;
        const bool Yield=Other!=INDEX_NONE && Consecutive>=FMath::Clamp(Limit,1,128);
        if(InFlight>0 && (Yield || Same==INDEX_NONE)) return INDEX_NONE;
        return (Yield || Same==INDEX_NONE) ? Other : Same;
    }
}
