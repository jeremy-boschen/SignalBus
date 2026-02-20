// Copyright Epic Games, Inc. All Rights Reserved.

#include "SignalBus/SignalBusRuntime.h"

#include "Engine/World.h"
#include "HAL/PlatformTime.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"

DEFINE_LOG_CATEGORY(LogSignalBus);

FSignalBusRuntime::FSignalBusRuntime(TWeakObjectPtr<UWorld> InOwningWorld, const FSignalBusRuntimeConfig& InConfig)
	: OwningWorld(InOwningWorld)
	, Config(InConfig)
{
	Config.AsyncGlobalQueueCap = FMath::Max(1, Config.AsyncGlobalQueueCap);
	Config.AsyncPerTopicQueueCap = FMath::Max(1, Config.AsyncPerTopicQueueCap);
	Config.MaxDispatchDepth = FMath::Max(1, Config.MaxDispatchDepth);
}

FSignalBusRuntime::~FSignalBusRuntime()
{
	Shutdown();
}

uint64 FSignalBusRuntime::RegisterListener(
	const FGameplayTag Topic,
	const UScriptStruct* ExpectedStructType,
	FRawListenerCallback&& Callback,
	const FSignalBusListenOptions& Options,
	const double CurrentWorldTimeSeconds)
{
	check(IsInGameThread());

	if (bIsShuttingDown)
	{
		return 0;
	}

	if (!Topic.IsValid() || !Callback)
	{
		UE_LOG(LogSignalBus, Warning, TEXT("RegisterListener failed due to invalid topic or callback."));
		return 0;
	}

	if (Options.MatchType == ESignalBusMatchType::Partial && ComputeTagDepth(Topic) <= 2)
	{
		UE_LOG(LogSignalBus, Warning, TEXT("Broad partial subscription on topic '%s'. This can cause high fan-out."), *Topic.ToString());
	}

	FListenerRecord Record;
	Record.HandleId = NextHandleId++;
	Record.Topic = Topic;
	Record.MatchType = Options.MatchType;
	Record.ExpectedStructType = ExpectedStructType;
	Record.bHadExpectedStruct = ExpectedStructType != nullptr;
	Record.Callback = MoveTemp(Callback);

	bool bReplayNow = false;

	{
		FScopeLock Lock(&ListenerCS);

		if (bIsDispatching)
		{
			FPendingListenerAdd& Pending = PendingAdds.AddDefaulted_GetRef();
			Pending.Record = MoveTemp(Record);
			Pending.bReplayStickyOnBind = Options.bReplayStickyOnBind;
		}
		else
		{
			TArray<FListenerRecord>& Listeners = ListenersByTopic.FindOrAdd(Record.Topic);
			Listeners.Add(Record);
			TopicByHandle.Add(Record.HandleId, Record.Topic);
			bReplayNow = Options.bReplayStickyOnBind;
		}
	}

	if (bReplayNow)
	{
		ReplayStickyForNewListener(Record, CurrentWorldTimeSeconds);
	}

	return Record.HandleId;
}

void FSignalBusRuntime::UnregisterListener(const uint64 HandleId)
{
	check(IsInGameThread());

	if (HandleId == 0)
	{
		return;
	}

	FScopeLock Lock(&ListenerCS);

	if (bIsDispatching)
	{
		PendingRemovals.Add(HandleId);
		return;
	}

	if (const FGameplayTag* Topic = TopicByHandle.Find(HandleId))
	{
		if (TArray<FListenerRecord>* List = ListenersByTopic.Find(*Topic))
		{
			List->RemoveAllSwap([HandleId](const FListenerRecord& Entry) { return Entry.HandleId == HandleId; });
			if (List->IsEmpty())
			{
				ListenersByTopic.Remove(*Topic);
			}
		}
		TopicByHandle.Remove(HandleId);
	}
}

bool FSignalBusRuntime::PublishSync(
	const FGameplayTag Topic,
	const UScriptStruct* StructType,
	const void* PayloadBytes,
	const FSignalBusPublishOptions& Options,
	const double WorldTimeSeconds)
{
	check(IsInGameThread());

	if (bIsShuttingDown)
	{
		return false;
	}

	if (!Topic.IsValid() || StructType == nullptr || PayloadBytes == nullptr)
	{
		UE_LOG(LogSignalBus, Warning, TEXT("PublishSync failed due to invalid topic or payload."));
		return false;
	}

	TRACE_CPUPROFILER_EVENT_SCOPE(FSignalBusRuntime::PublishSync);

	if (Options.bWriteSticky)
	{
		StoreStickyMessage(Topic, StructType, PayloadBytes, Options, WorldTimeSeconds);
	}

	++SyncPublishCount;
	TrackTopicStatSync(Topic);
	DispatchMessage(Topic, StructType, PayloadBytes, /*bFromAsync=*/false, WorldTimeSeconds);
	return true;
}

bool FSignalBusRuntime::TryDropOldestLocked(const FGameplayTag Topic, const bool bDropOldestForTopic)
{
	int32 RemoveIndex = INDEX_NONE;

	if (bDropOldestForTopic)
	{
		RemoveIndex = PendingAsyncMessages.IndexOfByPredicate(
			[&Topic](const FQueuedMessage& Message)
			{
				return Message.Topic == Topic;
			});
	}
	else if (!PendingAsyncMessages.IsEmpty())
	{
		RemoveIndex = 0;
	}

	if (RemoveIndex == INDEX_NONE)
	{
		return false;
	}

	const FGameplayTag RemovedTopic = PendingAsyncMessages[RemoveIndex].Topic;
	PendingAsyncMessages.RemoveAt(RemoveIndex, 1, EAllowShrinking::No);
	PendingAsyncCount = FMath::Max(0, PendingAsyncCount - 1);

	if (int32* Existing = PendingAsyncTopicCounts.Find(RemovedTopic))
	{
		--(*Existing);
		if (*Existing <= 0)
		{
			PendingAsyncTopicCounts.Remove(RemovedTopic);
		}
	}

	++DropCount;
	TrackTopicDrop(RemovedTopic);
	return true;
}

void FSignalBusRuntime::PushMessageLocked(FQueuedMessage&& Message)
{
	PendingAsyncMessages.Add(MoveTemp(Message));
	++PendingAsyncCount;
	++PendingAsyncTopicCounts.FindOrAdd(PendingAsyncMessages.Last().Topic);
}

bool FSignalBusRuntime::EnqueueAsync(
	const FGameplayTag Topic,
	const UScriptStruct* StructType,
	const void* PayloadBytes,
	const FSignalBusPublishOptions& Options)
{
	if (bIsShuttingDown)
	{
		return false;
	}

	if (!Topic.IsValid() || StructType == nullptr || PayloadBytes == nullptr)
	{
		UE_LOG(LogSignalBus, Warning, TEXT("EnqueueAsync failed due to invalid topic or payload."));
		return false;
	}

	TRACE_CPUPROFILER_EVENT_SCOPE(FSignalBusRuntime::EnqueueAsync);

	FQueuedMessage Message;
	Message.Topic = Topic;
	Message.Payload.InitializeAs(StructType, reinterpret_cast<const uint8*>(PayloadBytes));
	Message.PublishOptions = Options;
	Message.EnqueueSeconds = FPlatformTime::Seconds();

	bool bEnqueued = false;

	{
		FScopeLock Lock(&AsyncQueueCS);

		const int32 TopicCount = PendingAsyncTopicCounts.FindRef(Topic);
		const bool bGlobalFull = PendingAsyncCount >= Config.AsyncGlobalQueueCap;
		const bool bTopicFull = TopicCount >= Config.AsyncPerTopicQueueCap;

		if (bGlobalFull || bTopicFull)
		{
			ESignalBusDropPolicy DropPolicyToUse = Options.DropPolicy;
			if (DropPolicyToUse == ESignalBusDropPolicy::DropOldest)
			{
				const bool bDroppedOldest = TryDropOldestLocked(Topic, bTopicFull);
				if (!bDroppedOldest)
				{
					DropPolicyToUse = ESignalBusDropPolicy::DropNewest;
				}
			}

			if (DropPolicyToUse == ESignalBusDropPolicy::DropNewest)
			{
				++DropCount;
				TrackTopicDrop(Topic);
				return false;
			}
		}

		PushMessageLocked(MoveTemp(Message));
		bEnqueued = true;
	}

	if (bEnqueued)
	{
		++AsyncEnqueueCount;
		TrackTopicStatAsyncEnqueue(Topic);
	}

	return bEnqueued;
}

void FSignalBusRuntime::PruneExpiredSticky(const double WorldTimeSeconds)
{
	FScopeLock Lock(&StickyCS);

	for (auto It = StickyByTopic.CreateIterator(); It; ++It)
	{
		const FStickyMessage& Entry = It.Value();
		if (Entry.TTLSeconds > 0.0f && (WorldTimeSeconds - Entry.PublishWorldTimeSeconds) >= Entry.TTLSeconds)
		{
			It.RemoveCurrent();
		}
	}
}

void FSignalBusRuntime::ReplayStickyForNewListener(const FListenerRecord& Listener, const double WorldTimeSeconds)
{
	check(IsInGameThread());

	if (!Listener.Callback)
	{
		return;
	}

	PruneExpiredSticky(WorldTimeSeconds);

	TArray<TPair<FGameplayTag, FInstancedStruct>> MessagesToReplay;
	{
		FScopeLock Lock(&StickyCS);

		if (Listener.MatchType == ESignalBusMatchType::Exact)
		{
			if (const FStickyMessage* Sticky = StickyByTopic.Find(Listener.Topic))
			{
				MessagesToReplay.Emplace(Listener.Topic, Sticky->Payload);
			}
		}
		else
		{
			for (const TPair<FGameplayTag, FStickyMessage>& Pair : StickyByTopic)
			{
				if (Pair.Key.MatchesTag(Listener.Topic))
				{
					MessagesToReplay.Emplace(Pair.Key, Pair.Value.Payload);
				}
			}
		}
	}

	for (const TPair<FGameplayTag, FInstancedStruct>& Pair : MessagesToReplay)
	{
		const UScriptStruct* MessageStruct = Pair.Value.GetScriptStruct();
		if (MessageStruct == nullptr || Pair.Value.GetMemory() == nullptr)
		{
			continue;
		}

		if (Listener.bHadExpectedStruct)
		{
			if (!Listener.ExpectedStructType.IsValid())
			{
				continue;
			}

			if (!MessageStruct->IsChildOf(Listener.ExpectedStructType.Get()))
			{
				continue;
			}
		}

		Listener.Callback(Pair.Key, MessageStruct, Pair.Value.GetMemory());
		++StickyReplayCount;
	}
}

void FSignalBusRuntime::StoreStickyMessage(
	const FGameplayTag Topic,
	const UScriptStruct* StructType,
	const void* PayloadBytes,
	const FSignalBusPublishOptions& Options,
	const double WorldTimeSeconds)
{
	FStickyMessage Sticky;
	Sticky.Payload.InitializeAs(StructType, reinterpret_cast<const uint8*>(PayloadBytes));
	Sticky.PublishWorldTimeSeconds = WorldTimeSeconds;
	Sticky.TTLSeconds = FMath::Max(0.0f, Options.StickyTTLSeconds);

	FScopeLock Lock(&StickyCS);
	StickyByTopic.Add(Topic, MoveTemp(Sticky));
}

void FSignalBusRuntime::DispatchMessage(
	const FGameplayTag Topic,
	const UScriptStruct* StructType,
	const void* PayloadBytes,
	const bool bFromAsync,
	const double WorldTimeSeconds)
{
	check(IsInGameThread());

	bool bShouldApplyPending = false;

	{
		FScopeLock Lock(&ListenerCS);

		if (DispatchDepth >= Config.MaxDispatchDepth)
		{
			UE_LOG(LogSignalBus, Error, TEXT("SignalBus dispatch depth exceeded max depth %d on topic '%s'. Message dropped."),
				Config.MaxDispatchDepth, *Topic.ToString());
			return;
		}

		++DispatchDepth;
		bIsDispatching = true;
	}

	bool bOnInitialTag = true;
	for (FGameplayTag RoutingTag = Topic; RoutingTag.IsValid(); RoutingTag = RoutingTag.RequestDirectParent())
	{
		TArray<FListenerRecord> ListenerSnapshot;
		{
			FScopeLock Lock(&ListenerCS);
			if (const TArray<FListenerRecord>* Existing = ListenersByTopic.Find(RoutingTag))
			{
				ListenerSnapshot = *Existing;
			}
		}

		for (const FListenerRecord& Listener : ListenerSnapshot)
		{
			if (!bOnInitialTag && Listener.MatchType != ESignalBusMatchType::Partial)
			{
				continue;
			}

			if (Listener.bHadExpectedStruct && !Listener.ExpectedStructType.IsValid())
			{
				UnregisterListener(Listener.HandleId);
				continue;
			}

			if (Listener.bHadExpectedStruct && !StructType->IsChildOf(Listener.ExpectedStructType.Get()))
			{
				UE_LOG(LogSignalBus, Error,
					TEXT("SignalBus struct mismatch on topic '%s': published '%s', listener expected '%s'."),
					*Topic.ToString(),
					*GetPathNameSafe(StructType),
					*GetPathNameSafe(Listener.ExpectedStructType.Get()));
				continue;
			}

			Listener.Callback(Topic, StructType, PayloadBytes);
		}

		bOnInitialTag = false;
	}

	{
		FScopeLock Lock(&ListenerCS);
		--DispatchDepth;
		if (DispatchDepth == 0)
		{
			bIsDispatching = false;
			bShouldApplyPending = true;
		}
	}

	if (bShouldApplyPending)
	{
		ApplyPendingListenerMutations();
	}

	if (bFromAsync)
	{
		TrackTopicStatAsyncDispatch(Topic);
		++AsyncDispatchCount;
	}
}

void FSignalBusRuntime::FlushAsync(const double WorldTimeSeconds)
{
	check(IsInGameThread());

	if (bIsShuttingDown)
	{
		return;
	}

	TRACE_CPUPROFILER_EVENT_SCOPE(FSignalBusRuntime::FlushAsync);

	TArray<FQueuedMessage> LocalMessages;
	{
		FScopeLock Lock(&AsyncQueueCS);
		if (PendingAsyncMessages.IsEmpty())
		{
			return;
		}

		LocalMessages = MoveTemp(PendingAsyncMessages);
		PendingAsyncMessages.Reset();
		PendingAsyncTopicCounts.Reset();
		PendingAsyncCount = 0;
	}

	if (!OwningWorld.IsValid())
	{
		for (const FQueuedMessage& Message : LocalMessages)
		{
			++DropCount;
			TrackTopicDrop(Message.Topic);
		}

		UE_LOG(LogSignalBus, Warning, TEXT("SignalBus dropped %d async messages because world is invalid at flush time."), LocalMessages.Num());
		return;
	}

	TMap<FGameplayTag, TArray<FQueuedMessage>> PerTopic;
	TArray<FGameplayTag> TopicOrder;
	TopicOrder.Reserve(LocalMessages.Num());

	for (FQueuedMessage& Message : LocalMessages)
	{
		TArray<FQueuedMessage>& Queue = PerTopic.FindOrAdd(Message.Topic);
		if (Queue.IsEmpty())
		{
			TopicOrder.Add(Message.Topic);
		}
		Queue.Add(MoveTemp(Message));
	}

	TMap<FGameplayTag, int32> TopicReadIndex;
	int32 DispatchedThisFlush = 0;
	const double StartSeconds = FPlatformTime::Seconds();
	const bool bHasMessageBudget = Config.MaxAsyncMessagesPerFlush > 0;
	const bool bHasTimeBudget = Config.MaxAsyncFlushTimeMs > 0.0f;
	bool bHitBudget = false;

	while (true)
	{
		bool bAnyDispatchedInPass = false;

		for (const FGameplayTag Topic : TopicOrder)
		{
			int32& ReadIndex = TopicReadIndex.FindOrAdd(Topic);
			TArray<FQueuedMessage>& Queue = PerTopic.FindChecked(Topic);
			if (ReadIndex >= Queue.Num())
			{
				continue;
			}

			bAnyDispatchedInPass = true;
			FQueuedMessage& Message = Queue[ReadIndex++];

			if (Message.PublishOptions.bWriteSticky)
			{
				StoreStickyMessage(Topic, Message.Payload.GetScriptStruct(), Message.Payload.GetMemory(), Message.PublishOptions, WorldTimeSeconds);
			}

			DispatchMessage(Topic, Message.Payload.GetScriptStruct(), Message.Payload.GetMemory(), /*bFromAsync=*/true, WorldTimeSeconds);
			++DispatchedThisFlush;

			if (bHasMessageBudget && DispatchedThisFlush >= Config.MaxAsyncMessagesPerFlush)
			{
				bHitBudget = true;
				break;
			}

			if (bHasTimeBudget)
			{
				const double ElapsedMs = (FPlatformTime::Seconds() - StartSeconds) * 1000.0;
				if (ElapsedMs >= Config.MaxAsyncFlushTimeMs)
				{
					bHitBudget = true;
					break;
				}
			}
		}

		if (bHitBudget || !bAnyDispatchedInPass)
		{
			break;
		}
	}

	if (!bHitBudget)
	{
		return;
	}

	TArray<FQueuedMessage> Leftovers;
	for (const FGameplayTag Topic : TopicOrder)
	{
		const int32 ReadIndex = TopicReadIndex.FindRef(Topic);
		TArray<FQueuedMessage>& Queue = PerTopic.FindChecked(Topic);
		for (int32 Index = ReadIndex; Index < Queue.Num(); ++Index)
		{
			Leftovers.Add(MoveTemp(Queue[Index]));
		}
	}

	if (Leftovers.IsEmpty())
	{
		return;
	}

	{
		FScopeLock Lock(&AsyncQueueCS);

		TArray<FQueuedMessage> Rebuilt;
		Rebuilt.Reserve(Leftovers.Num() + PendingAsyncMessages.Num());
		for (FQueuedMessage& Leftover : Leftovers)
		{
			Rebuilt.Add(MoveTemp(Leftover));
		}
		for (FQueuedMessage& Existing : PendingAsyncMessages)
		{
			Rebuilt.Add(MoveTemp(Existing));
		}

		PendingAsyncMessages = MoveTemp(Rebuilt);
		PendingAsyncTopicCounts.Reset();
		PendingAsyncCount = 0;
		for (const FQueuedMessage& Message : PendingAsyncMessages)
		{
			++PendingAsyncCount;
			++PendingAsyncTopicCounts.FindOrAdd(Message.Topic);
		}
	}
}

void FSignalBusRuntime::ApplyPendingListenerAdds()
{
	check(IsInGameThread());

	TArray<FPendingListenerAdd> LocalAdds;
	{
		FScopeLock Lock(&ListenerCS);
		LocalAdds = MoveTemp(PendingAdds);
		PendingAdds.Reset();
	}

	TArray<FListenerRecord> StickyReplayTargets;
	double CurrentWorldTime = 0.0;
	if (const UWorld* World = OwningWorld.Get())
	{
		CurrentWorldTime = World->GetTimeSeconds();
	}

	{
		FScopeLock Lock(&ListenerCS);
		for (const FPendingListenerAdd& Pending : LocalAdds)
		{
			TArray<FListenerRecord>& List = ListenersByTopic.FindOrAdd(Pending.Record.Topic);
			List.Add(Pending.Record);
			TopicByHandle.Add(Pending.Record.HandleId, Pending.Record.Topic);

			if (Pending.bReplayStickyOnBind)
			{
				StickyReplayTargets.Add(Pending.Record);
			}
		}
	}

	for (const FListenerRecord& Listener : StickyReplayTargets)
	{
		ReplayStickyForNewListener(Listener, CurrentWorldTime);
	}
}

void FSignalBusRuntime::ApplyPendingListenerRemovals()
{
	check(IsInGameThread());

	TArray<uint64> LocalRemovals;
	{
		FScopeLock Lock(&ListenerCS);
		LocalRemovals = MoveTemp(PendingRemovals);
		PendingRemovals.Reset();
	}

	FScopeLock Lock(&ListenerCS);
	for (const uint64 HandleId : LocalRemovals)
	{
		if (const FGameplayTag* Topic = TopicByHandle.Find(HandleId))
		{
			if (TArray<FListenerRecord>* List = ListenersByTopic.Find(*Topic))
			{
				List->RemoveAllSwap([HandleId](const FListenerRecord& Entry) { return Entry.HandleId == HandleId; });
				if (List->IsEmpty())
				{
					ListenersByTopic.Remove(*Topic);
				}
			}
			TopicByHandle.Remove(HandleId);
		}
	}
}

void FSignalBusRuntime::ApplyPendingListenerMutations()
{
	check(IsInGameThread());
	ApplyPendingListenerAdds();
	ApplyPendingListenerRemovals();
}

void FSignalBusRuntime::Shutdown()
{
	if (bIsShuttingDown.exchange(true))
	{
		return;
	}

	{
		FScopeLock Lock(&ListenerCS);
		ListenersByTopic.Reset();
		TopicByHandle.Reset();
		PendingAdds.Reset();
		PendingRemovals.Reset();
		DispatchDepth = 0;
		bIsDispatching = false;
	}

	{
		FScopeLock Lock(&AsyncQueueCS);
		PendingAsyncMessages.Reset();
		PendingAsyncTopicCounts.Reset();
		PendingAsyncCount = 0;
	}

	{
		FScopeLock Lock(&StickyCS);
		StickyByTopic.Reset();
	}
}

void FSignalBusRuntime::TrackTopicStatSync(const FGameplayTag Topic)
{
	FScopeLock Lock(&TopicStatsCS);
	++TopicStats.FindOrAdd(Topic).SyncPublished;
}

void FSignalBusRuntime::TrackTopicStatAsyncEnqueue(const FGameplayTag Topic)
{
	FScopeLock Lock(&TopicStatsCS);
	++TopicStats.FindOrAdd(Topic).AsyncEnqueued;
}

void FSignalBusRuntime::TrackTopicStatAsyncDispatch(const FGameplayTag Topic)
{
	FScopeLock Lock(&TopicStatsCS);
	++TopicStats.FindOrAdd(Topic).AsyncDispatched;
}

void FSignalBusRuntime::TrackTopicDrop(const FGameplayTag Topic)
{
	FScopeLock Lock(&TopicStatsCS);
	++TopicStats.FindOrAdd(Topic).Dropped;
}

int32 FSignalBusRuntime::ComputeTagDepth(const FGameplayTag Tag)
{
	if (!Tag.IsValid())
	{
		return 0;
	}

	const FString TagString = Tag.ToString();
	int32 Depth = 1;
	for (const TCHAR Character : TagString)
	{
		if (Character == TCHAR('.'))
		{
			++Depth;
		}
	}

	return Depth;
}

void FSignalBusRuntime::DumpListeners() const
{
	FScopeLock Lock(&ListenerCS);

	int32 TotalListeners = 0;
	for (const TPair<FGameplayTag, TArray<FListenerRecord>>& Pair : ListenersByTopic)
	{
		TotalListeners += Pair.Value.Num();
	}

	UE_LOG(LogSignalBus, Display, TEXT("SignalBus listeners: %d topics, %d listeners"), ListenersByTopic.Num(), TotalListeners);
	for (const TPair<FGameplayTag, TArray<FListenerRecord>>& Pair : ListenersByTopic)
	{
		UE_LOG(LogSignalBus, Display, TEXT("  Topic '%s': %d listeners"), *Pair.Key.ToString(), Pair.Value.Num());
	}
}

void FSignalBusRuntime::DumpQueue() const
{
	FScopeLock Lock(&AsyncQueueCS);

	UE_LOG(
		LogSignalBus,
		Display,
		TEXT("SignalBus queue: pending=%d global_cap=%d per_topic_cap=%d enqueued=%llu dispatched=%llu dropped=%llu"),
		PendingAsyncCount,
		Config.AsyncGlobalQueueCap,
		Config.AsyncPerTopicQueueCap,
		AsyncEnqueueCount.load(),
		AsyncDispatchCount.load(),
		DropCount.load());
}

void FSignalBusRuntime::DumpTopicStats() const
{
	FScopeLock Lock(&TopicStatsCS);

	UE_LOG(LogSignalBus, Display, TEXT("SignalBus topic stats (%d topics):"), TopicStats.Num());
	for (const TPair<FGameplayTag, FTopicStats>& Pair : TopicStats)
	{
		const FTopicStats& Stats = Pair.Value;
		UE_LOG(
			LogSignalBus,
			Display,
			TEXT("  '%s': sync=%llu async_enq=%llu async_dispatch=%llu drops=%llu"),
			*Pair.Key.ToString(),
			Stats.SyncPublished,
			Stats.AsyncEnqueued,
			Stats.AsyncDispatched,
			Stats.Dropped);
	}
}
