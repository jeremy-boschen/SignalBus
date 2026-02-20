// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "Containers/Array.h"
#include "Containers/Map.h"
#include "Containers/UnrealString.h"
#include "CoreMinimal.h"
#include "HAL/CriticalSection.h"
#include "Misc/ScopeLock.h"
#include "SignalBus/SignalBusTypes.h"
#include "StructUtils/InstancedStruct.h"
#include "Templates/SharedPointer.h"

class UWorld;

DECLARE_LOG_CATEGORY_EXTERN(LogSignalBus, Log, All);

class SIGNALBUS_API FSignalBusRuntime : public TSharedFromThis<FSignalBusRuntime, ESPMode::ThreadSafe>
{
public:
	using FRawListenerCallback = TFunction<void(FGameplayTag, const UScriptStruct*, const void*)>;

	explicit FSignalBusRuntime(TWeakObjectPtr<UWorld> InOwningWorld, const FSignalBusRuntimeConfig& InConfig);
	~FSignalBusRuntime();

	UE_NONCOPYABLE(FSignalBusRuntime);

	uint64 RegisterListener(
		const FGameplayTag Topic,
		const UScriptStruct* ExpectedStructType,
		FRawListenerCallback&& Callback,
		const FSignalBusListenOptions& Options,
		double CurrentWorldTimeSeconds);

	void UnregisterListener(uint64 HandleId);

	bool PublishSync(
		const FGameplayTag Topic,
		const UScriptStruct* StructType,
		const void* PayloadBytes,
		const FSignalBusPublishOptions& Options,
		double WorldTimeSeconds);

	bool EnqueueAsync(
		const FGameplayTag Topic,
		const UScriptStruct* StructType,
		const void* PayloadBytes,
		const FSignalBusPublishOptions& Options);

	template <typename TPayload>
	bool EnqueueAsync(const FGameplayTag Topic, const TPayload& Payload, const FSignalBusPublishOptions& Options = {})
	{
		const UScriptStruct* StructType = TBaseStructure<TPayload>::Get();
		return EnqueueAsync(Topic, StructType, &Payload, Options);
	}

	void FlushAsync(double WorldTimeSeconds);

	void Shutdown();

	void DumpListeners() const;
	void DumpQueue() const;
	void DumpTopicStats() const;

private:
	struct FListenerRecord
	{
		uint64 HandleId = 0;
		FGameplayTag Topic;
		ESignalBusMatchType MatchType = ESignalBusMatchType::Exact;
		TWeakObjectPtr<const UScriptStruct> ExpectedStructType;
		bool bHadExpectedStruct = false;
		FRawListenerCallback Callback;
	};

	struct FQueuedMessage
	{
		FGameplayTag Topic;
		FInstancedStruct Payload;
		FSignalBusPublishOptions PublishOptions;
		double EnqueueSeconds = 0.0;
	};

	struct FStickyMessage
	{
		FInstancedStruct Payload;
		double PublishWorldTimeSeconds = 0.0;
		float TTLSeconds = 0.0f;
	};

	struct FTopicStats
	{
		uint64 SyncPublished = 0;
		uint64 AsyncEnqueued = 0;
		uint64 AsyncDispatched = 0;
		uint64 Dropped = 0;
	};

	struct FPendingListenerAdd
	{
		FListenerRecord Record;
		bool bReplayStickyOnBind = false;
	};

	void ApplyPendingListenerMutations();
	void ApplyPendingListenerAdds();
	void ApplyPendingListenerRemovals();
	void PruneExpiredSticky(double WorldTimeSeconds);
	void ReplayStickyForNewListener(const FListenerRecord& Listener, double WorldTimeSeconds);
	void StoreStickyMessage(const FGameplayTag Topic, const UScriptStruct* StructType, const void* PayloadBytes, const FSignalBusPublishOptions& Options, double WorldTimeSeconds);
	void DispatchMessage(const FGameplayTag Topic, const UScriptStruct* StructType, const void* PayloadBytes, bool bFromAsync, double WorldTimeSeconds);

	bool TryDropOldestLocked(const FGameplayTag Topic, bool bDropOldestForTopic);
	void PushMessageLocked(FQueuedMessage&& Message);
	void TrackTopicStatSync(const FGameplayTag Topic);
	void TrackTopicStatAsyncEnqueue(const FGameplayTag Topic);
	void TrackTopicStatAsyncDispatch(const FGameplayTag Topic);
	void TrackTopicDrop(const FGameplayTag Topic);
	static int32 ComputeTagDepth(const FGameplayTag Tag);

private:
	TWeakObjectPtr<UWorld> OwningWorld;
	FSignalBusRuntimeConfig Config;

	mutable FCriticalSection ListenerCS;
	TMap<FGameplayTag, TArray<FListenerRecord>> ListenersByTopic;
	TMap<uint64, FGameplayTag> TopicByHandle;
	uint64 NextHandleId = 1;
	int32 DispatchDepth = 0;
	bool bIsDispatching = false;
	TArray<FPendingListenerAdd> PendingAdds;
	TArray<uint64> PendingRemovals;

	mutable FCriticalSection AsyncQueueCS;
	TArray<FQueuedMessage> PendingAsyncMessages;
	TMap<FGameplayTag, int32> PendingAsyncTopicCounts;
	int32 PendingAsyncCount = 0;

	mutable FCriticalSection StickyCS;
	TMap<FGameplayTag, FStickyMessage> StickyByTopic;

	mutable FCriticalSection TopicStatsCS;
	TMap<FGameplayTag, FTopicStats> TopicStats;

	std::atomic<uint64> SyncPublishCount = 0;
	std::atomic<uint64> AsyncEnqueueCount = 0;
	std::atomic<uint64> AsyncDispatchCount = 0;
	std::atomic<uint64> DropCount = 0;
	std::atomic<uint64> StickyReplayCount = 0;
	std::atomic<bool> bIsShuttingDown = false;
};
