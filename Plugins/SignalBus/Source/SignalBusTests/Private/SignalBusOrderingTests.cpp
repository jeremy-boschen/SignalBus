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
	FSignalBusSyncListenerOrderDeterminismTest,
	"SignalBus.Sync.ListenerOrderDeterminism",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSignalBusSyncListenerOrderDeterminismTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	const FGameplayTag Tag = RequireTag(*this, TEXT("SignalBus.Test.Sync"));
	if (!Tag.IsValid())
	{
		return false;
	}

	const TSharedRef<FSignalBusRuntime, ESPMode::ThreadSafe> Runtime = MakeShared<FSignalBusRuntime, ESPMode::ThreadSafe>(TWeakObjectPtr<UWorld>(), FSignalBusRuntimeConfig());
	TArray<int32> CallOrder;
	TArray<uint64> Handles;
	Handles.Reserve(3);

	for (int32 ListenerId = 1; ListenerId <= 3; ++ListenerId)
	{
		const uint64 Handle = Runtime->RegisterListener(
			Tag,
			FSignalBusPublishOptions::StaticStruct(),
			[ListenerId, &CallOrder](const FGameplayTag ActualTopic, const UScriptStruct* StructType, const void* PayloadBytes)
			{
				(void)ActualTopic;
				(void)StructType;
				(void)PayloadBytes;
				CallOrder.Add(ListenerId);
			},
			FSignalBusListenOptions(),
			0.0);
		Handles.Add(Handle);
	}

	const FSignalBusPublishOptions Payload = MakePayload(1.0f);
	TestTrue(TEXT("First sync publish succeeds."), Runtime->PublishSync(Tag, FSignalBusPublishOptions::StaticStruct(), &Payload, FSignalBusPublishOptions(), 1.0));
	TestTrue(TEXT("Second sync publish succeeds."), Runtime->PublishSync(Tag, FSignalBusPublishOptions::StaticStruct(), &Payload, FSignalBusPublishOptions(), 2.0));

	const TArray<int32> ExpectedOrder{ 1, 2, 3, 1, 2, 3 };
	TestEqual(TEXT("Sync dispatch follows listener registration order deterministically."), CallOrder, ExpectedOrder);

	for (const uint64 Handle : Handles)
	{
		Runtime->UnregisterListener(Handle);
	}

	Runtime->Shutdown();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSignalBusAsyncListenerOrderWithinTopicTest,
	"SignalBus.Async.ListenerOrderWithinTopic",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSignalBusAsyncListenerOrderWithinTopicTest::RunTest(const FString& Parameters)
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
	TArray<int32> CallOrder;
	TArray<uint64> Handles;
	Handles.Reserve(3);

	for (int32 ListenerId = 1; ListenerId <= 3; ++ListenerId)
	{
		const uint64 Handle = Runtime->RegisterListener(
			Tag,
			FSignalBusPublishOptions::StaticStruct(),
			[ListenerId, &CallOrder](const FGameplayTag ActualTopic, const UScriptStruct* StructType, const void* PayloadBytes)
			{
				(void)ActualTopic;
				(void)StructType;
				const int32 Marker = FMath::RoundToInt(ReadMarker(PayloadBytes));
				CallOrder.Add(Marker * 10 + ListenerId);
			},
			FSignalBusListenOptions(),
			0.0);
		Handles.Add(Handle);
	}

	const FSignalBusPublishOptions Payload1 = MakePayload(1.0f);
	const FSignalBusPublishOptions Payload2 = MakePayload(2.0f);

	TestTrue(TEXT("First async enqueue succeeds."), Runtime->EnqueueAsync(Tag, FSignalBusPublishOptions::StaticStruct(), &Payload1, FSignalBusPublishOptions()));
	TestTrue(TEXT("Second async enqueue succeeds."), Runtime->EnqueueAsync(Tag, FSignalBusPublishOptions::StaticStruct(), &Payload2, FSignalBusPublishOptions()));

	Runtime->FlushAsync(1.0);

	const TArray<int32> ExpectedOrder{ 11, 12, 13, 21, 22, 23 };
	TestEqual(TEXT("Async dispatch preserves listener order within each topic message."), CallOrder, ExpectedOrder);

	for (const uint64 Handle : Handles)
	{
		Runtime->UnregisterListener(Handle);
	}

	Runtime->Shutdown();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSignalBusAsyncOrderingAcrossFramesTest,
	"SignalBus.Async.OrderingStabilityAcrossFrames",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSignalBusAsyncOrderingAcrossFramesTest::RunTest(const FString& Parameters)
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
	Config.MaxAsyncMessagesPerFlush = 1;
	Config.MaxAsyncFlushTimeMs = 0.0f;

	const TSharedRef<FSignalBusRuntime, ESPMode::ThreadSafe> Runtime = MakeShared<FSignalBusRuntime, ESPMode::ThreadSafe>(MakeWeakObjectPtr(StubWorld), Config);
	TArray<int32> CallOrder;
	TArray<uint64> Handles;
	Handles.Reserve(3);

	for (int32 ListenerId = 1; ListenerId <= 3; ++ListenerId)
	{
		const uint64 Handle = Runtime->RegisterListener(
			Tag,
			FSignalBusPublishOptions::StaticStruct(),
			[ListenerId, &CallOrder](const FGameplayTag ActualTopic, const UScriptStruct* StructType, const void* PayloadBytes)
			{
				(void)ActualTopic;
				(void)StructType;
				const int32 Marker = FMath::RoundToInt(ReadMarker(PayloadBytes));
				CallOrder.Add(Marker * 10 + ListenerId);
			},
			FSignalBusListenOptions(),
			0.0);
		Handles.Add(Handle);
	}

	const FSignalBusPublishOptions Payload1 = MakePayload(1.0f);
	const FSignalBusPublishOptions Payload2 = MakePayload(2.0f);
	TestTrue(TEXT("Async enqueue 1 succeeds."), Runtime->EnqueueAsync(Tag, FSignalBusPublishOptions::StaticStruct(), &Payload1, FSignalBusPublishOptions()));
	TestTrue(TEXT("Async enqueue 2 succeeds."), Runtime->EnqueueAsync(Tag, FSignalBusPublishOptions::StaticStruct(), &Payload2, FSignalBusPublishOptions()));

	Runtime->FlushAsync(1.0);
	TestEqual(TEXT("First frame flush dispatches one message."), CallOrder.Num(), 3);

	Runtime->FlushAsync(2.0);
	TestEqual(TEXT("Second frame flush dispatches the second message."), CallOrder.Num(), 6);

	const TArray<int32> ExpectedOrder{ 11, 12, 13, 21, 22, 23 };
	TestEqual(TEXT("Listener ordering remains stable across flush frames."), CallOrder, ExpectedOrder);

	for (const uint64 Handle : Handles)
	{
		Runtime->UnregisterListener(Handle);
	}

	Runtime->Shutdown();
	return true;
}

#endif
