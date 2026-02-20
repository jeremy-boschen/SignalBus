// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "SignalBus/SignalBusRuntime.h"
#include "SignalBus/SignalBusTypes.h"
#include "Subsystems/WorldSubsystem.h"

#include "SignalBusWorldSubsystem.generated.h"

UCLASS(Config = Game)
class SIGNALBUS_API USignalBusWorldSubsystem : public UTickableWorldSubsystem
{
	GENERATED_BODY()

public:
	static USignalBusWorldSubsystem& Get(const UObject* WorldContextObject);
	static bool HasInstance(const UObject* WorldContextObject);
	static TSharedPtr<FSignalBusRuntime, ESPMode::ThreadSafe> GetSharedRuntime(const UObject* WorldContextObject);

	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;
	virtual void Tick(float DeltaTime) override;
	virtual TStatId GetStatId() const override;
	virtual bool IsTickableInEditor() const override
	{
		return true;
	}

	template <typename TPayload>
	void PublishSync(const FGameplayTag Topic, const TPayload& Payload, const FSignalBusPublishOptions& Options = {})
	{
		check(IsInGameThread());

		if (!Runtime.IsValid())
		{
			return;
		}

		const UScriptStruct* StructType = TBaseStructure<TPayload>::Get();
		Runtime->PublishSync(Topic, StructType, &Payload, Options, GetWorldRef().GetTimeSeconds());
	}

	template <typename TPayload>
	bool EnqueueAsync(const FGameplayTag Topic, const TPayload& Payload, const FSignalBusPublishOptions& Options = {})
	{
		if (!Runtime.IsValid())
		{
			return false;
		}

		const UScriptStruct* StructType = TBaseStructure<TPayload>::Get();
		return Runtime->EnqueueAsync(Topic, StructType, &Payload, Options);
	}

	template <typename TPayload>
	FSignalBusListenerHandle RegisterListener(
		const FGameplayTag Topic,
		TFunction<void(FGameplayTag, const TPayload&)>&& Callback,
		const FSignalBusListenOptions& Options = {})
	{
		check(IsInGameThread());

		if (!Runtime.IsValid())
		{
			return FSignalBusListenerHandle();
		}

		auto RawCallback = [InnerCallback = MoveTemp(Callback)](const FGameplayTag ActualTopic, const UScriptStruct* StructType, const void* PayloadBytes)
		{
			InnerCallback(ActualTopic, *reinterpret_cast<const TPayload*>(PayloadBytes));
		};

		const UScriptStruct* StructType = TBaseStructure<TPayload>::Get();
		const uint64 HandleId = Runtime->RegisterListener(Topic, StructType, MoveTemp(RawCallback), Options, GetWorldRef().GetTimeSeconds());
		return HandleId != 0 ? FSignalBusListenerHandle(this, Topic, HandleId) : FSignalBusListenerHandle();
	}

	template <typename TPayload, typename TOwner = UObject>
	FSignalBusListenerHandle RegisterListener(
		const FGameplayTag Topic,
		TOwner* OwnerObject,
		void(TOwner::* Callback)(FGameplayTag, const TPayload&),
		const FSignalBusListenOptions& Options = {})
	{
		check(IsInGameThread());

		TWeakObjectPtr<TOwner> WeakOwner(OwnerObject);
		return RegisterListener<TPayload>(
			Topic,
			[WeakOwner, Callback](const FGameplayTag ActualTopic, const TPayload& Payload)
			{
				if (TOwner* StrongOwner = WeakOwner.Get())
				{
					(StrongOwner->*Callback)(ActualTopic, Payload);
				}
			},
			Options);
	}

	void UnregisterListener(const FSignalBusListenerHandle& Handle);

	void DumpListeners() const;
	void DumpQueue() const;
	void DumpTopicStats() const;

	static void DumpListenersForAllWorlds();
	static void DumpQueuesForAllWorlds();
	static void DumpTopicStatsForAllWorlds();

private:
	UPROPERTY(Config, EditAnywhere, Category = "SignalBus|Async", meta = (ClampMin = "1"))
	int32 AsyncGlobalQueueCap = 8192;

	UPROPERTY(Config, EditAnywhere, Category = "SignalBus|Async", meta = (ClampMin = "1"))
	int32 AsyncPerTopicQueueCap = 512;

	UPROPERTY(Config, EditAnywhere, Category = "SignalBus|Async", meta = (ClampMin = "0"))
	int32 MaxAsyncMessagesPerFlush = 1024;

	UPROPERTY(Config, EditAnywhere, Category = "SignalBus|Async", meta = (ClampMin = "0.0"))
	float MaxAsyncFlushTimeMs = 2.0f;

	UPROPERTY(Config, EditAnywhere, Category = "SignalBus|Dispatch", meta = (ClampMin = "1"))
	int32 MaxDispatchDepth = 32;

	UPROPERTY(Config, EditAnywhere, Category = "SignalBus|Async")
	ESignalBusDropPolicy DefaultDropPolicy = ESignalBusDropPolicy::DropNewest;

	TSharedPtr<FSignalBusRuntime, ESPMode::ThreadSafe> Runtime;
};
