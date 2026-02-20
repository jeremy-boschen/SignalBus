// Copyright Epic Games, Inc. All Rights Reserved.

#if WITH_DEV_AUTOMATION_TESTS

#include "Engine/World.h"
#include "Misc/AutomationTest.h"
#include "SignalBus/SignalBusRuntime.h"
#include "SignalBus/SignalBusTypes.h"
#include "SignalBusTestHelpers.h"
#include "SignalBusTestPayloadTypes.h"
#include "UObject/GarbageCollection.h"
#include "UObject/Package.h"
#include "UObject/UObjectGlobals.h"

using namespace SignalBusTestHelpers;

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSignalBusPayloadCopyIsolationTest,
	"SignalBus.Payload.CopyIsolation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSignalBusPayloadCopyIsolationTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	const FGameplayTag Tag = RequireTag(*this, TEXT("SignalBus.Test.Payload.CopyIsolation"));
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

	int32 CallbackCount = 0;
	FSignalBusCopyIsolationPayload ReceivedPayload;

	const uint64 Handle = Runtime->RegisterListener(
		Tag,
		FSignalBusCopyIsolationPayload::StaticStruct(),
		[&CallbackCount, &ReceivedPayload](const FGameplayTag ActualTopic, const UScriptStruct* StructType, const void* PayloadBytes)
		{
			(void)ActualTopic;
			(void)StructType;
			++CallbackCount;
			ReceivedPayload = *static_cast<const FSignalBusCopyIsolationPayload*>(PayloadBytes);
		},
		FSignalBusListenOptions(),
		0.0);

	TestNotEqual(TEXT("Listener registration returns a valid handle."), Handle, uint64(0));

	FSignalBusCopyIsolationPayload SourcePayload;
	SourcePayload.Label = TEXT("Original");
	SourcePayload.Values = { 1, 2, 3 };
	SourcePayload.Version = 1;

	TestTrue(TEXT("Async enqueue succeeds."), Runtime->EnqueueAsync(Tag, FSignalBusCopyIsolationPayload::StaticStruct(), &SourcePayload, FSignalBusPublishOptions()));

	SourcePayload.Label = TEXT("Mutated");
	SourcePayload.Values.Add(999);
	SourcePayload.Version = 2;

	Runtime->FlushAsync(1.0);

	TestEqual(TEXT("Listener receives one async callback."), CallbackCount, 1);
	TestEqual(TEXT("Dispatched payload keeps original label snapshot."), ReceivedPayload.Label, FString(TEXT("Original")));
	TestEqual(TEXT("Dispatched payload keeps original version snapshot."), ReceivedPayload.Version, 1);
	TestEqual(TEXT("Dispatched payload keeps original array length snapshot."), ReceivedPayload.Values.Num(), 3);
	if (ReceivedPayload.Values.Num() == 3)
	{
		TestEqual(TEXT("Dispatched payload keeps original array data."), ReceivedPayload.Values[2], 3);
	}

	Runtime->UnregisterListener(Handle);
	Runtime->Shutdown();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSignalBusPayloadDestructorExecutionTest,
	"SignalBus.Payload.DestructorExecution",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSignalBusPayloadDestructorExecutionTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	const FGameplayTag Tag = RequireTag(*this, TEXT("SignalBus.Test.Payload.Destructor"));
	if (!Tag.IsValid())
	{
		return false;
	}

	FSignalBusDestructorProbePayload::ResetCounters();

	{
		UWorld* StubWorld = NewObject<UWorld>(GetTransientPackage(), NAME_None, RF_Transient);
		TestNotNull(TEXT("A stub world is available for async flush."), StubWorld);
		if (StubWorld == nullptr)
		{
			return false;
		}

		const TSharedRef<FSignalBusRuntime, ESPMode::ThreadSafe> Runtime = MakeShared<FSignalBusRuntime, ESPMode::ThreadSafe>(MakeWeakObjectPtr(StubWorld), FSignalBusRuntimeConfig());

		{
			FSignalBusDestructorProbePayload Payload;
			Payload.Marker = 77;
			Payload.Values = { 7, 8, 9 };

			const FSignalBusPublishOptions StickyWriteOptions = MakePublishOptions(/*bWriteSticky=*/true, /*StickyTTLSeconds=*/10.0f);
			TestTrue(TEXT("Async enqueue succeeds for destructor probe payload."), Runtime->EnqueueAsync(Tag, FSignalBusDestructorProbePayload::StaticStruct(), &Payload, FSignalBusPublishOptions()));
			TestTrue(TEXT("Sticky publish succeeds for destructor probe payload."), Runtime->PublishSync(Tag, FSignalBusDestructorProbePayload::StaticStruct(), &Payload, StickyWriteOptions, 1.0));
		}

		Runtime->FlushAsync(2.0);
		Runtime->Shutdown();
	}

	TestTrue(TEXT("Destructor probe payload instances are destroyed at least once."), FSignalBusDestructorProbePayload::GetDestructCount() > 0);
	TestEqual(TEXT("No destructor probe payload instances remain live after shutdown."), FSignalBusDestructorProbePayload::GetLiveCount(), 0);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSignalBusPayloadWeakObjectInvalidationTest,
	"SignalBus.Payload.WeakObjectInvalidation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSignalBusPayloadWeakObjectInvalidationTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	const FGameplayTag Tag = RequireTag(*this, TEXT("SignalBus.Test.Payload.Weak"));
	if (!Tag.IsValid())
	{
		return false;
	}

	const TSharedRef<FSignalBusRuntime, ESPMode::ThreadSafe> Runtime = MakeShared<FSignalBusRuntime, ESPMode::ThreadSafe>(TWeakObjectPtr<UWorld>(), FSignalBusRuntimeConfig());

	UWorld* WeakTarget = NewObject<UWorld>(GetTransientPackage(), NAME_None, RF_Transient);
	TestNotNull(TEXT("Weak target object exists before GC."), WeakTarget);
	if (WeakTarget == nullptr)
	{
		return false;
	}

	FSignalBusWeakObjectPayload Payload;
	Payload.WeakObject = WeakTarget;
	Payload.Marker = 1;

	WeakTarget->MarkAsGarbage();
	CollectGarbage(RF_NoFlags);

	int32 CallbackCount = 0;
	bool bWeakWasValidInCallback = true;

	const uint64 Handle = Runtime->RegisterListener(
		Tag,
		FSignalBusWeakObjectPayload::StaticStruct(),
		[&CallbackCount, &bWeakWasValidInCallback](const FGameplayTag ActualTopic, const UScriptStruct* StructType, const void* PayloadBytes)
		{
			(void)ActualTopic;
			(void)StructType;
			++CallbackCount;
			const FSignalBusWeakObjectPayload* Received = static_cast<const FSignalBusWeakObjectPayload*>(PayloadBytes);
			bWeakWasValidInCallback = Received->WeakObject.IsValid();
		},
		FSignalBusListenOptions(),
		0.0);
	TestNotEqual(TEXT("Listener registration returns a valid handle."), Handle, uint64(0));

	TestTrue(TEXT("PublishSync succeeds with weak payload."), Runtime->PublishSync(Tag, FSignalBusWeakObjectPayload::StaticStruct(), &Payload, FSignalBusPublishOptions(), 1.0));
	TestEqual(TEXT("Weak payload listener receives one callback."), CallbackCount, 1);
	TestFalse(TEXT("Weak UObject reference is invalidated after GC."), bWeakWasValidInCallback);

	Runtime->UnregisterListener(Handle);
	Runtime->Shutdown();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSignalBusPayloadAsyncWeakReferenceSafetyTest,
	"SignalBus.Payload.AsyncWeakReferenceSafety",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSignalBusPayloadAsyncWeakReferenceSafetyTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	const FGameplayTag Tag = RequireTag(*this, TEXT("SignalBus.Test.Payload.Weak.Async"));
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
	StubWorld->AddToRoot();

	const TSharedRef<FSignalBusRuntime, ESPMode::ThreadSafe> Runtime = MakeShared<FSignalBusRuntime, ESPMode::ThreadSafe>(MakeWeakObjectPtr(StubWorld), FSignalBusRuntimeConfig());

	UWorld* WeakTarget = NewObject<UWorld>(GetTransientPackage(), NAME_None, RF_Transient);
	TestNotNull(TEXT("Weak target object exists before async enqueue."), WeakTarget);
	if (WeakTarget == nullptr)
	{
		return false;
	}

	FSignalBusWeakObjectPayload Payload;
	Payload.WeakObject = WeakTarget;
	Payload.Marker = 2;

	int32 CallbackCount = 0;
	bool bWeakWasValidInCallback = true;

	const uint64 Handle = Runtime->RegisterListener(
		Tag,
		FSignalBusWeakObjectPayload::StaticStruct(),
		[&CallbackCount, &bWeakWasValidInCallback](const FGameplayTag ActualTopic, const UScriptStruct* StructType, const void* PayloadBytes)
		{
			(void)ActualTopic;
			(void)StructType;
			++CallbackCount;
			const FSignalBusWeakObjectPayload* Received = static_cast<const FSignalBusWeakObjectPayload*>(PayloadBytes);
			bWeakWasValidInCallback = Received->WeakObject.IsValid();
		},
		FSignalBusListenOptions(),
		0.0);
	TestNotEqual(TEXT("Listener registration returns a valid handle."), Handle, uint64(0));

	TestTrue(TEXT("Async enqueue succeeds for weak payload."), Runtime->EnqueueAsync(Tag, FSignalBusWeakObjectPayload::StaticStruct(), &Payload, FSignalBusPublishOptions()));

	WeakTarget->MarkAsGarbage();
	CollectGarbage(RF_NoFlags);

	Runtime->FlushAsync(1.0);

	TestEqual(TEXT("Async weak payload listener receives one callback."), CallbackCount, 1);
	TestFalse(TEXT("Async weak UObject reference is invalid when flushed after GC."), bWeakWasValidInCallback);

	Runtime->UnregisterListener(Handle);
	Runtime->Shutdown();
	StubWorld->RemoveFromRoot();
	return true;
}

#endif
