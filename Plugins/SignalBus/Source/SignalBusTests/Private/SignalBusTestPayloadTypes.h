// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"

#include <atomic>

#include "SignalBusTestPayloadTypes.generated.h"

USTRUCT()
struct FSignalBusCopyIsolationPayload
{
	GENERATED_BODY()

	UPROPERTY()
	FString Label;

	UPROPERTY()
	TArray<int32> Values;

	UPROPERTY()
	int32 Version = 0;
};

USTRUCT()
struct FSignalBusDestructorProbePayload
{
	GENERATED_BODY()

	UPROPERTY()
	int32 Marker = 0;

	UPROPERTY()
	TArray<int32> Values;

	FSignalBusDestructorProbePayload();
	FSignalBusDestructorProbePayload(const FSignalBusDestructorProbePayload& Other);
	~FSignalBusDestructorProbePayload();

	static void ResetCounters();
	static int32 GetLiveCount();
	static int32 GetDestructCount();

private:
	static std::atomic<int32> LiveCount;
	static std::atomic<int32> DestructCount;
};

USTRUCT()
struct FSignalBusWeakObjectPayload
{
	GENERATED_BODY()

	UPROPERTY()
	TWeakObjectPtr<UObject> WeakObject;

	UPROPERTY()
	int32 Marker = 0;
};
