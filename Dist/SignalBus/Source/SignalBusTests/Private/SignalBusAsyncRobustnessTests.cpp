// Copyright Epic Games, Inc. All Rights Reserved.

#if WITH_DEV_AUTOMATION_TESTS

#include "Async/Async.h"
#include "Engine/World.h"
#include "Misc/AutomationTest.h"
#include "SignalBus/SignalBusRuntime.h"
#include "SignalBus/SignalBusTypes.h"
#include "SignalBusTestHelpers.h"
#include "UObject/Package.h"
#include "UObject/UObjectGlobals.h"

using namespace SignalBusTestHelpers;

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSignalBusAsyncMultiThreadEnqueueTest,
	"SignalBus.Async.MultiThreadEnqueue.AllMessagesDelivered",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSignalBusAsyncMultiThreadEnqueueTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	const FGameplayTag Tag = RequireTag(*this, TEXT("SignalBus.Test.Async"));
	if (!Tag.IsValid())
	{
		return false;
	}

	UWorld* StubWorld = NewObject<UWorld>(GetTransientPackage(), NAME_None, RF_Transient);
	TestNotNull(TEXT("A stub world is available for async flush."), StubWorld);
	if (StubWorld == nullptr)
	{
		return false;
	}

	const TSharedRef<FSignalBusRuntime, ESPMode::ThreadSafe> Runtime = MakeShared<FSignalBusRuntime, ESPMode::ThreadSafe>(MakeWeakObjectPtr(StubWorld), FSignalBusRuntimeConfig());

	TSet<int32> SeenMarkers;
	int32 DispatchCount = 0;

	const uint64 Handle = Runtime->RegisterListener(
		Tag,
		FSignalBusPublishOptions::StaticStruct(),
		[&SeenMarkers, &DispatchCount](const FGameplayTag ActualTopic, const UScriptStruct* StructType, const void* PayloadBytes)
		{
			(void)ActualTopic;
			(void)StructType;
			SeenMarkers.Add(FMath::RoundToInt(ReadMarker(PayloadBytes)));
			++DispatchCount;
		},
		FSignalBusListenOptions(),
		0.0);
	TestNotEqual(TEXT("Listener registration returns a valid handle."), Handle, uint64(0));

	const int32 ProducerCount = 4;
	const int32 MessagesPerProducer = 64;
	const int32 ExpectedTotal = ProducerCount * MessagesPerProducer;
	TAtomic<int32> FailedEnqueues(0);

	TArray<TFuture<void>> ProducerTasks;
	ProducerTasks.Reserve(ProducerCount);

	for (int32 ProducerId = 0; ProducerId < ProducerCount; ++ProducerId)
	{
		ProducerTasks.Add(Async(EAsyncExecution::ThreadPool, [Runtime, Tag, ProducerId, MessagesPerProducer, &FailedEnqueues]()
		{
			for (int32 Index = 0; Index < MessagesPerProducer; ++Index)
			{
				const int32 Marker = ProducerId * 10000 + Index;
				const FSignalBusPublishOptions Payload = MakePayload(static_cast<float>(Marker));
				if (!Runtime->EnqueueAsync(Tag, FSignalBusPublishOptions::StaticStruct(), &Payload, FSignalBusPublishOptions()))
				{
					++FailedEnqueues;
				}
			}
		}));
	}

	for (TFuture<void>& Task : ProducerTasks)
	{
		Task.Wait();
	}

	TestEqual(TEXT("No messages dropped during enqueue stress under default queue caps."), static_cast<int32>(FailedEnqueues.Load()), 0);

	Runtime->FlushAsync(1.0);
	TestEqual(TEXT("All enqueued async messages dispatch after flush."), DispatchCount, ExpectedTotal);
	TestEqual(TEXT("All dispatched markers are unique."), SeenMarkers.Num(), ExpectedTotal);

	Runtime->UnregisterListener(Handle);
	Runtime->Shutdown();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSignalBusAsyncDropNewestTest,
	"SignalBus.Async.DropNewest.WhenQueueSaturated",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSignalBusAsyncDropNewestTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	const FGameplayTag Tag = RequireTag(*this, TEXT("SignalBus.Test.Async.Drop"));
	if (!Tag.IsValid())
	{
		return false;
	}

	UWorld* StubWorld = NewObject<UWorld>(GetTransientPackage(), NAME_None, RF_Transient);
	TestNotNull(TEXT("A stub world is available for async flush."), StubWorld);
	if (StubWorld == nullptr)
	{
		return false;
	}

	FSignalBusRuntimeConfig Config;
	Config.AsyncGlobalQueueCap = 2;
	Config.AsyncPerTopicQueueCap = 2;

	const TSharedRef<FSignalBusRuntime, ESPMode::ThreadSafe> Runtime = MakeShared<FSignalBusRuntime, ESPMode::ThreadSafe>(MakeWeakObjectPtr(StubWorld), Config);

	TArray<int32> DispatchedMarkers;
	const uint64 Handle = Runtime->RegisterListener(
		Tag,
		FSignalBusPublishOptions::StaticStruct(),
		[&DispatchedMarkers](const FGameplayTag ActualTopic, const UScriptStruct* StructType, const void* PayloadBytes)
		{
			(void)ActualTopic;
			(void)StructType;
			DispatchedMarkers.Add(FMath::RoundToInt(ReadMarker(PayloadBytes)));
		},
		FSignalBusListenOptions(),
		0.0);
	TestNotEqual(TEXT("Listener registration returns a valid handle."), Handle, uint64(0));

	const FSignalBusPublishOptions Payload1 = MakePayload(1.0f);
	const FSignalBusPublishOptions Payload2 = MakePayload(2.0f);
	const FSignalBusPublishOptions Payload3 = MakePayload(3.0f);

	FSignalBusPublishOptions DropNewestOptions;
	DropNewestOptions.DropPolicy = ESignalBusDropPolicy::DropNewest;

	TestTrue(TEXT("First enqueue succeeds."), Runtime->EnqueueAsync(Tag, FSignalBusPublishOptions::StaticStruct(), &Payload1, FSignalBusPublishOptions()));
	TestTrue(TEXT("Second enqueue succeeds."), Runtime->EnqueueAsync(Tag, FSignalBusPublishOptions::StaticStruct(), &Payload2, FSignalBusPublishOptions()));
	TestFalse(TEXT("Third enqueue is rejected by drop-newest policy."), Runtime->EnqueueAsync(Tag, FSignalBusPublishOptions::StaticStruct(), &Payload3, DropNewestOptions));

	Runtime->FlushAsync(1.0);
	TestEqual(TEXT("Only the first two queued messages dispatch."), DispatchedMarkers.Num(), 2);
	if (DispatchedMarkers.Num() == 2)
	{
		TestEqual(TEXT("First dispatched marker remains intact."), DispatchedMarkers[0], 1);
		TestEqual(TEXT("Second dispatched marker remains intact."), DispatchedMarkers[1], 2);
	}

	Runtime->UnregisterListener(Handle);
	Runtime->Shutdown();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSignalBusAsyncDropOldestTest,
	"SignalBus.Async.DropOldest.WhenQueueSaturated",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSignalBusAsyncDropOldestTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	const FGameplayTag Tag = RequireTag(*this, TEXT("SignalBus.Test.Async.Drop"));
	if (!Tag.IsValid())
	{
		return false;
	}

	UWorld* StubWorld = NewObject<UWorld>(GetTransientPackage(), NAME_None, RF_Transient);
	TestNotNull(TEXT("A stub world is available for async flush."), StubWorld);
	if (StubWorld == nullptr)
	{
		return false;
	}

	FSignalBusRuntimeConfig Config;
	Config.AsyncGlobalQueueCap = 2;
	Config.AsyncPerTopicQueueCap = 2;

	const TSharedRef<FSignalBusRuntime, ESPMode::ThreadSafe> Runtime = MakeShared<FSignalBusRuntime, ESPMode::ThreadSafe>(MakeWeakObjectPtr(StubWorld), Config);

	TArray<int32> DispatchedMarkers;
	const uint64 Handle = Runtime->RegisterListener(
		Tag,
		FSignalBusPublishOptions::StaticStruct(),
		[&DispatchedMarkers](const FGameplayTag ActualTopic, const UScriptStruct* StructType, const void* PayloadBytes)
		{
			(void)ActualTopic;
			(void)StructType;
			DispatchedMarkers.Add(FMath::RoundToInt(ReadMarker(PayloadBytes)));
		},
		FSignalBusListenOptions(),
		0.0);
	TestNotEqual(TEXT("Listener registration returns a valid handle."), Handle, uint64(0));

	const FSignalBusPublishOptions Payload1 = MakePayload(1.0f);
	const FSignalBusPublishOptions Payload2 = MakePayload(2.0f);
	const FSignalBusPublishOptions Payload3 = MakePayload(3.0f);

	FSignalBusPublishOptions DropOldestOptions;
	DropOldestOptions.DropPolicy = ESignalBusDropPolicy::DropOldest;

	TestTrue(TEXT("First enqueue succeeds."), Runtime->EnqueueAsync(Tag, FSignalBusPublishOptions::StaticStruct(), &Payload1, FSignalBusPublishOptions()));
	TestTrue(TEXT("Second enqueue succeeds."), Runtime->EnqueueAsync(Tag, FSignalBusPublishOptions::StaticStruct(), &Payload2, FSignalBusPublishOptions()));
	TestTrue(TEXT("Third enqueue succeeds by dropping the oldest queued message."), Runtime->EnqueueAsync(Tag, FSignalBusPublishOptions::StaticStruct(), &Payload3, DropOldestOptions));

	Runtime->FlushAsync(1.0);
	TestEqual(TEXT("Queue dispatch count matches queue cap."), DispatchedMarkers.Num(), 2);
	if (DispatchedMarkers.Num() == 2)
	{
		TestEqual(TEXT("Oldest marker is dropped and second marker is first dispatched."), DispatchedMarkers[0], 2);
		TestEqual(TEXT("Newest marker is retained."), DispatchedMarkers[1], 3);
	}

	Runtime->UnregisterListener(Handle);
	Runtime->Shutdown();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSignalBusAsyncFlushBudgetTest,
	"SignalBus.Async.FlushBudget.MaxMessagesPerFlushRespected",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSignalBusAsyncFlushBudgetTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	const FGameplayTag Tag = RequireTag(*this, TEXT("SignalBus.Test.Async"));
	if (!Tag.IsValid())
	{
		return false;
	}

	UWorld* StubWorld = NewObject<UWorld>(GetTransientPackage(), NAME_None, RF_Transient);
	TestNotNull(TEXT("A stub world is available for async flush."), StubWorld);
	if (StubWorld == nullptr)
	{
		return false;
	}

	FSignalBusRuntimeConfig Config;
	Config.MaxAsyncMessagesPerFlush = 2;
	Config.MaxAsyncFlushTimeMs = 0.0f;

	const TSharedRef<FSignalBusRuntime, ESPMode::ThreadSafe> Runtime = MakeShared<FSignalBusRuntime, ESPMode::ThreadSafe>(MakeWeakObjectPtr(StubWorld), Config);

	TArray<int32> DispatchedMarkers;
	const uint64 Handle = Runtime->RegisterListener(
		Tag,
		FSignalBusPublishOptions::StaticStruct(),
		[&DispatchedMarkers](const FGameplayTag ActualTopic, const UScriptStruct* StructType, const void* PayloadBytes)
		{
			(void)ActualTopic;
			(void)StructType;
			DispatchedMarkers.Add(FMath::RoundToInt(ReadMarker(PayloadBytes)));
		},
		FSignalBusListenOptions(),
		0.0);
	TestNotEqual(TEXT("Listener registration returns a valid handle."), Handle, uint64(0));

	for (int32 Marker = 1; Marker <= 5; ++Marker)
	{
		const FSignalBusPublishOptions Payload = MakePayload(static_cast<float>(Marker));
		TestTrue(TEXT("Enqueue succeeds under queue capacity."), Runtime->EnqueueAsync(Tag, FSignalBusPublishOptions::StaticStruct(), &Payload, FSignalBusPublishOptions()));
	}

	Runtime->FlushAsync(1.0);
	TestEqual(TEXT("First flush dispatches up to configured message budget."), DispatchedMarkers.Num(), 2);

	Runtime->FlushAsync(2.0);
	TestEqual(TEXT("Second flush dispatches next budget window."), DispatchedMarkers.Num(), 4);

	Runtime->FlushAsync(3.0);
	TestEqual(TEXT("Third flush drains final leftover message."), DispatchedMarkers.Num(), 5);

	if (DispatchedMarkers.Num() == 5)
	{
		for (int32 Index = 0; Index < 5; ++Index)
		{
			TestEqual(TEXT("Per-topic FIFO order is preserved across flushes."), DispatchedMarkers[Index], Index + 1);
		}
	}

	Runtime->UnregisterListener(Handle);
	Runtime->Shutdown();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSignalBusMixedSyncAsyncOrderingTest,
	"SignalBus.Async.MixedSyncAndAsync.SyncImmediateAsyncAfterFlush",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSignalBusMixedSyncAsyncOrderingTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	const FGameplayTag Tag = RequireTag(*this, TEXT("SignalBus.Test.Async.Mixed"));
	if (!Tag.IsValid())
	{
		return false;
	}

	UWorld* StubWorld = NewObject<UWorld>(GetTransientPackage(), NAME_None, RF_Transient);
	TestNotNull(TEXT("A stub world is available for async flush."), StubWorld);
	if (StubWorld == nullptr)
	{
		return false;
	}

	const TSharedRef<FSignalBusRuntime, ESPMode::ThreadSafe> Runtime = MakeShared<FSignalBusRuntime, ESPMode::ThreadSafe>(MakeWeakObjectPtr(StubWorld), FSignalBusRuntimeConfig());

	TArray<int32> ObservedOrder;
	const uint64 Handle = Runtime->RegisterListener(
		Tag,
		FSignalBusPublishOptions::StaticStruct(),
		[&ObservedOrder](const FGameplayTag ActualTopic, const UScriptStruct* StructType, const void* PayloadBytes)
		{
			(void)ActualTopic;
			(void)StructType;
			ObservedOrder.Add(FMath::RoundToInt(ReadMarker(PayloadBytes)));
		},
		FSignalBusListenOptions(),
		0.0);
	TestNotEqual(TEXT("Listener registration returns a valid handle."), Handle, uint64(0));

	const FSignalBusPublishOptions Sync1 = MakePayload(1.0f);
	const FSignalBusPublishOptions Async = MakePayload(100.0f);
	const FSignalBusPublishOptions Sync2 = MakePayload(2.0f);

	TestTrue(TEXT("First sync publish succeeds."), Runtime->PublishSync(Tag, FSignalBusPublishOptions::StaticStruct(), &Sync1, FSignalBusPublishOptions(), 1.0));
	TestTrue(TEXT("Async enqueue succeeds."), Runtime->EnqueueAsync(Tag, FSignalBusPublishOptions::StaticStruct(), &Async, FSignalBusPublishOptions()));
	TestTrue(TEXT("Second sync publish succeeds."), Runtime->PublishSync(Tag, FSignalBusPublishOptions::StaticStruct(), &Sync2, FSignalBusPublishOptions(), 2.0));

	TestEqual(TEXT("Only sync messages are observed before flush."), ObservedOrder.Num(), 2);
	if (ObservedOrder.Num() == 2)
	{
		TestEqual(TEXT("Sync publish 1 is delivered immediately."), ObservedOrder[0], 1);
		TestEqual(TEXT("Sync publish 2 is delivered immediately."), ObservedOrder[1], 2);
	}

	Runtime->FlushAsync(3.0);
	TestEqual(TEXT("Async message is delivered after flush."), ObservedOrder.Num(), 3);
	if (ObservedOrder.Num() == 3)
	{
		TestEqual(TEXT("Async marker arrives only after flush."), ObservedOrder[2], 100);
	}

	Runtime->UnregisterListener(Handle);
	Runtime->Shutdown();
	return true;
}

#endif
