// Copyright Epic Games, Inc. All Rights Reserved.

#if WITH_DEV_AUTOMATION_TESTS

#include "Engine/World.h"
#include "Misc/AutomationTest.h"
#include "SignalBus/SignalBusRuntime.h"
#include "SignalBus/SignalBusTypes.h"
#include "UObject/Package.h"
#include "UObject/UObjectGlobals.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSignalBusAsyncFifoTest,
	"SignalBus.Async.PerTopicFifoFlush",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSignalBusAsyncFifoTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	const FGameplayTag AsyncTag = FGameplayTag::RequestGameplayTag(FName(TEXT("SignalBus.Test.Async")), false);
	TestTrue(TEXT("Async gameplay tag is registered."), AsyncTag.IsValid());
	if (!AsyncTag.IsValid())
	{
		return false;
	}

	UWorld* StubWorld = NewObject<UWorld>(GetTransientPackage(), NAME_None, RF_Transient);
	TestNotNull(TEXT("A stub world object is available for async flush checks."), StubWorld);
	if (StubWorld == nullptr)
	{
		return false;
	}

	FSignalBusRuntimeConfig Config;
	TSharedRef<FSignalBusRuntime, ESPMode::ThreadSafe> Runtime = MakeShared<FSignalBusRuntime, ESPMode::ThreadSafe>(MakeWeakObjectPtr(StubWorld), Config);

	TArray<float> DispatchedOrder;

	const uint64 Handle = Runtime->RegisterListener(
		AsyncTag,
		FSignalBusPublishOptions::StaticStruct(),
		[&DispatchedOrder](const FGameplayTag ActualTopic, const UScriptStruct* StructType, const void* PayloadBytes)
		{
			(void)ActualTopic;
			(void)StructType;
			const FSignalBusPublishOptions* Payload = static_cast<const FSignalBusPublishOptions*>(PayloadBytes);
			DispatchedOrder.Add(Payload->StickyTTLSeconds);
		},
		FSignalBusListenOptions(),
		0.0);

	TestNotEqual(TEXT("Async listener registration returns a valid handle."), Handle, uint64(0));

	FSignalBusPublishOptions FirstPayload;
	FirstPayload.StickyTTLSeconds = 1.0f;

	FSignalBusPublishOptions SecondPayload;
	SecondPayload.StickyTTLSeconds = 2.0f;

	FSignalBusPublishOptions ThirdPayload;
	ThirdPayload.StickyTTLSeconds = 3.0f;

	const bool bEnqueuedFirst = Runtime->EnqueueAsync(
		AsyncTag,
		FSignalBusPublishOptions::StaticStruct(),
		&FirstPayload,
		FSignalBusPublishOptions());
	const bool bEnqueuedSecond = Runtime->EnqueueAsync(
		AsyncTag,
		FSignalBusPublishOptions::StaticStruct(),
		&SecondPayload,
		FSignalBusPublishOptions());
	const bool bEnqueuedThird = Runtime->EnqueueAsync(
		AsyncTag,
		FSignalBusPublishOptions::StaticStruct(),
		&ThirdPayload,
		FSignalBusPublishOptions());

	TestTrue(TEXT("First async message enqueues successfully."), bEnqueuedFirst);
	TestTrue(TEXT("Second async message enqueues successfully."), bEnqueuedSecond);
	TestTrue(TEXT("Third async message enqueues successfully."), bEnqueuedThird);

	Runtime->FlushAsync(1.0);

	TestEqual(TEXT("All enqueued messages are dispatched."), DispatchedOrder.Num(), 3);
	if (DispatchedOrder.Num() == 3)
	{
		TestEqual(TEXT("Per-topic FIFO order element 0."), DispatchedOrder[0], 1.0f);
		TestEqual(TEXT("Per-topic FIFO order element 1."), DispatchedOrder[1], 2.0f);
		TestEqual(TEXT("Per-topic FIFO order element 2."), DispatchedOrder[2], 3.0f);
	}

	Runtime->UnregisterListener(Handle);
	Runtime->Shutdown();

	return true;
}

#endif
