// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "GameplayTagContainer.h"
#include "UObject/Object.h"
#include "UObject/WeakObjectPtrTemplates.h"

#include "SignalBusTypes.generated.h"

class USignalBusWorldSubsystem;

UENUM(BlueprintType)
enum class ESignalBusMatchType : uint8
{
	Exact = 0,
	Partial = 1
};

UENUM(BlueprintType)
enum class ESignalBusDropPolicy : uint8
{
	DropNewest = 0,
	DropOldest = 1
};

USTRUCT(BlueprintType)
struct SIGNALBUS_API FSignalBusPublishOptions
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SignalBus")
	bool bWriteSticky = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SignalBus", meta = (ClampMin = "0.0"))
	float StickyTTLSeconds = 0.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SignalBus")
	ESignalBusDropPolicy DropPolicy = ESignalBusDropPolicy::DropNewest;
};

USTRUCT(BlueprintType)
struct SIGNALBUS_API FSignalBusListenOptions
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SignalBus")
	ESignalBusMatchType MatchType = ESignalBusMatchType::Exact;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SignalBus")
	bool bReplayStickyOnBind = false;
};

USTRUCT(BlueprintType)
struct SIGNALBUS_API FSignalBusRuntimeConfig
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SignalBus", meta = (ClampMin = "1"))
	int32 AsyncGlobalQueueCap = 8192;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SignalBus", meta = (ClampMin = "1"))
	int32 AsyncPerTopicQueueCap = 512;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SignalBus", meta = (ClampMin = "0"))
	int32 MaxAsyncMessagesPerFlush = 1024;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SignalBus", meta = (ClampMin = "0.0"))
	float MaxAsyncFlushTimeMs = 2.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SignalBus", meta = (ClampMin = "1"))
	int32 MaxDispatchDepth = 32;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SignalBus")
	ESignalBusDropPolicy DefaultDropPolicy = ESignalBusDropPolicy::DropNewest;
};

USTRUCT(BlueprintType)
struct SIGNALBUS_API FSignalBusListenerHandle
{
	GENERATED_BODY()

public:
	FSignalBusListenerHandle() = default;

	bool IsValid() const
	{
		return HandleId != 0;
	}

	void Unregister();

private:
	UPROPERTY(Transient)
	TWeakObjectPtr<UObject> Subsystem;

	UPROPERTY(Transient)
	FGameplayTag Topic;

	UPROPERTY(Transient)
	uint64 HandleId = 0;

	friend class USignalBusWorldSubsystem;
	FSignalBusListenerHandle(UObject* InSubsystem, const FGameplayTag InTopic, const uint64 InHandleId)
		: Subsystem(InSubsystem)
		, Topic(InTopic)
		, HandleId(InHandleId)
	{
	}
};
