#pragma once

#include "CoreMinimal.h"
#include "Commandlets/Commandlet.h"
#include "ShiftSamplesCommandlet.generated.h"

UCLASS()
class UShiftSamplesCommandlet final : public UCommandlet
{
    GENERATED_BODY()
public:
    UShiftSamplesCommandlet();
    virtual int32 Main(const FString& Params) override;
};
