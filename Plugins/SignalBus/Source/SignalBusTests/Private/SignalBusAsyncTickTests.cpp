// Copyright Epic Games, Inc. All Rights Reserved.

#if WITH_DEV_AUTOMATION_TESTS

#include "Engine/World.h"
#include "Misc/AutomationTest.h"
#include "SignalBus/SignalBusRuntime.h"
#include "SignalBus/SignalBusTypes.h"
#include "SignalBusTestHelpers.h"
#include "UObject/Package.h"
#include "UObject/UObjectGlobals.h"

using namespace SignalBusTestHelpers;

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSignalBusAsyncTickPhaseOrderingTest,
	"SignalBus.Async.TickPhaseOrdering",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSignalBusAsyncTickPhaseOrderingTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	const FGameplayTag Tag = RequireTag(*this, TEXT("SignalBus.Test.Async.TickPhase"));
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

	TArray<int32> ObservedMarkers;
	const uint64 Handle = Runtime->RegisterListener(
		Tag,
		FSignalBusPublishOptions::StaticStruct(),
		[&ObservedMarkers](const FGameplayTag ActualTopic, const UScriptStruct* StructType, const void* PayloadBytes)
		{
			(void)ActualTopic;
			(void)StructType;
			ObservedMarkers.Add(FMath::RoundToInt(ReadMarker(PayloadBytes)));
		},
		FSignalBusListenOptions(),
		0.0);
	TestNotEqual(TEXT("Listener registration returns a valid handle."), Handle, uint64(0));

	const FSignalBusPublishOptions AsyncPayload = MakePayload(100.0f);
	const FSignalBusPublishOptions SyncPayload = MakePayload(1.0f);

	TestTrue(TEXT("Async enqueue succeeds."), Runtime->EnqueueAsync(Tag, FSignalBusPublishOptions::StaticStruct(), &AsyncPayload, FSignalBusPublishOptions()));
	TestTrue(TEXT("Sync publish succeeds."), Runtime->PublishSync(Tag, FSignalBusPublishOptions::StaticStruct(), &SyncPayload, FSignalBusPublishOptions(), 1.0));

	TestEqual(TEXT("Only sync payload is observed before flush."), ObservedMarkers.Num(), 1);
	if (ObservedMarkers.Num() == 1)
	{
		TestEqual(TEXT("Sync marker is dispatched immediately."), ObservedMarkers[0], 1);
	}

	Runtime->FlushAsync(2.0);
	TestEqual(TEXT("Async payload is dispatched on tick flush."), ObservedMarkers.Num(), 2);
	if (ObservedMarkers.Num() == 2)
	{
		TestEqual(TEXT("Async marker arrives after sync marker."), ObservedMarkers[1], 100);
	}

	Runtime->UnregisterListener(Handle);
	Runtime->Shutdown();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSignalBusAsyncMultiTickFlushConsistencyTest,
	"SignalBus.Async.MultiTickFlushConsistency",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSignalBusAsyncMultiTickFlushConsistencyTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	const FGameplayTag Tag = RequireTag(*this, TEXT("SignalBus.Test.Async.TickPhase.MultiTick"));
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

	TArray<int32> ObservedMarkers;
	const uint64 Handle = Runtime->RegisterListener(
		Tag,
		FSignalBusPublishOptions::StaticStruct(),
		[&ObservedMarkers](const FGameplayTag ActualTopic, const UScriptStruct* StructType, const void* PayloadBytes)
		{
			(void)ActualTopic;
			(void)StructType;
			ObservedMarkers.Add(FMath::RoundToInt(ReadMarker(PayloadBytes)));
		},
		FSignalBusListenOptions(),
		0.0);
	TestNotEqual(TEXT("Listener registration returns a valid handle."), Handle, uint64(0));

	for (int32 Marker = 1; Marker <= 5; ++Marker)
	{
		const FSignalBusPublishOptions Payload = MakePayload(static_cast<float>(Marker));
		TestTrue(TEXT("Async enqueue succeeds."), Runtime->EnqueueAsync(Tag, FSignalBusPublishOptions::StaticStruct(), &Payload, FSignalBusPublishOptions()));
	}

	Runtime->FlushAsync(1.0);
	TestEqual(TEXT("Tick 1 flush dispatches first budgeted batch."), ObservedMarkers.Num(), 2);

	Runtime->FlushAsync(2.0);
	TestEqual(TEXT("Tick 2 flush dispatches second budgeted batch."), ObservedMarkers.Num(), 4);

	Runtime->FlushAsync(3.0);
	TestEqual(TEXT("Tick 3 flush dispatches final remainder."), ObservedMarkers.Num(), 5);

	if (ObservedMarkers.Num() == 5)
	{
		for (int32 Index = 0; Index < 5; ++Index)
		{
			TestEqual(TEXT("Multi-tick flush preserves async FIFO ordering."), ObservedMarkers[Index], Index + 1);
		}
	}

	Runtime->UnregisterListener(Handle);
	Runtime->Shutdown();
	return true;
}

#endif
