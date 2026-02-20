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
	FSignalBusRuntimeIsolationTest,
	"SignalBus.World.MultiRuntimeIsolation.NoCrossDispatch",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSignalBusRuntimeIsolationTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	const FGameplayTag Tag = RequireTag(*this, TEXT("SignalBus.Test.World"));
	if (!Tag.IsValid())
	{
		return false;
	}

	UWorld* WorldA = NewObject<UWorld>(GetTransientPackage(), NAME_None, RF_Transient);
	UWorld* WorldB = NewObject<UWorld>(GetTransientPackage(), NAME_None, RF_Transient);
	TestNotNull(TEXT("World A stub exists."), WorldA);
	TestNotNull(TEXT("World B stub exists."), WorldB);
	if (WorldA == nullptr || WorldB == nullptr)
	{
		return false;
	}

	const TSharedRef<FSignalBusRuntime, ESPMode::ThreadSafe> RuntimeA = MakeShared<FSignalBusRuntime, ESPMode::ThreadSafe>(MakeWeakObjectPtr(WorldA), FSignalBusRuntimeConfig());
	const TSharedRef<FSignalBusRuntime, ESPMode::ThreadSafe> RuntimeB = MakeShared<FSignalBusRuntime, ESPMode::ThreadSafe>(MakeWeakObjectPtr(WorldB), FSignalBusRuntimeConfig());

	int32 CallsA = 0;
	int32 CallsB = 0;

	const uint64 HandleA = RuntimeA->RegisterListener(
		Tag,
		FSignalBusPublishOptions::StaticStruct(),
		[&CallsA](const FGameplayTag ActualTopic, const UScriptStruct* StructType, const void* PayloadBytes)
		{
			(void)ActualTopic;
			(void)StructType;
			(void)PayloadBytes;
			++CallsA;
		},
		FSignalBusListenOptions(),
		0.0);
	const uint64 HandleB = RuntimeB->RegisterListener(
		Tag,
		FSignalBusPublishOptions::StaticStruct(),
		[&CallsB](const FGameplayTag ActualTopic, const UScriptStruct* StructType, const void* PayloadBytes)
		{
			(void)ActualTopic;
			(void)StructType;
			(void)PayloadBytes;
			++CallsB;
		},
		FSignalBusListenOptions(),
		0.0);

	TestNotEqual(TEXT("Runtime A listener handle is valid."), HandleA, uint64(0));
	TestNotEqual(TEXT("Runtime B listener handle is valid."), HandleB, uint64(0));

	const FSignalBusPublishOptions Payload = MakePayload(201.0f);

	TestTrue(TEXT("Runtime A publish succeeds."), RuntimeA->PublishSync(Tag, FSignalBusPublishOptions::StaticStruct(), &Payload, FSignalBusPublishOptions(), 1.0));
	TestEqual(TEXT("Runtime A listener receives its message."), CallsA, 1);
	TestEqual(TEXT("Runtime B listener is not affected by runtime A publish."), CallsB, 0);

	TestTrue(TEXT("Runtime B publish succeeds."), RuntimeB->PublishSync(Tag, FSignalBusPublishOptions::StaticStruct(), &Payload, FSignalBusPublishOptions(), 1.0));
	TestEqual(TEXT("Runtime A listener count remains unchanged."), CallsA, 1);
	TestEqual(TEXT("Runtime B listener receives its message."), CallsB, 1);

	RuntimeA->UnregisterListener(HandleA);
	RuntimeB->UnregisterListener(HandleB);
	RuntimeA->Shutdown();
	RuntimeB->Shutdown();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSignalBusAsyncInvalidWorldFlushTest,
	"SignalBus.World.AsyncDroppedWhenWorldInvalidAtFlush",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSignalBusAsyncInvalidWorldFlushTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	const FGameplayTag Tag = RequireTag(*this, TEXT("SignalBus.Test.World"));
	if (!Tag.IsValid())
	{
		return false;
	}

	const TSharedRef<FSignalBusRuntime, ESPMode::ThreadSafe> Runtime = MakeShared<FSignalBusRuntime, ESPMode::ThreadSafe>(TWeakObjectPtr<UWorld>(), FSignalBusRuntimeConfig());

	int32 CallbackCount = 0;
	const uint64 Handle = Runtime->RegisterListener(
		Tag,
		FSignalBusPublishOptions::StaticStruct(),
		[&CallbackCount](const FGameplayTag ActualTopic, const UScriptStruct* StructType, const void* PayloadBytes)
		{
			(void)ActualTopic;
			(void)StructType;
			(void)PayloadBytes;
			++CallbackCount;
		},
		FSignalBusListenOptions(),
		0.0);

	TestNotEqual(TEXT("Listener registration returns a valid handle."), Handle, uint64(0));

	for (int32 Marker = 0; Marker < 3; ++Marker)
	{
		const FSignalBusPublishOptions Payload = MakePayload(static_cast<float>(300 + Marker));
		TestTrue(TEXT("Async enqueue succeeds before flush."), Runtime->EnqueueAsync(Tag, FSignalBusPublishOptions::StaticStruct(), &Payload, FSignalBusPublishOptions()));
	}

	Runtime->FlushAsync(1.0);
	TestEqual(TEXT("No async callbacks fire when world is invalid at flush time."), CallbackCount, 0);

	Runtime->UnregisterListener(Handle);
	Runtime->Shutdown();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSignalBusShutdownGuardTest,
	"SignalBus.World.ShutdownGuardsPublishAndEnqueue",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSignalBusShutdownGuardTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	const FGameplayTag Tag = RequireTag(*this, TEXT("SignalBus.Test.World"));
	if (!Tag.IsValid())
	{
		return false;
	}

	UWorld* StubWorld = NewObject<UWorld>(GetTransientPackage(), NAME_None, RF_Transient);
	TestNotNull(TEXT("A stub world exists."), StubWorld);
	if (StubWorld == nullptr)
	{
		return false;
	}

	const TSharedRef<FSignalBusRuntime, ESPMode::ThreadSafe> Runtime = MakeShared<FSignalBusRuntime, ESPMode::ThreadSafe>(MakeWeakObjectPtr(StubWorld), FSignalBusRuntimeConfig());

	int32 CallbackCount = 0;
	const uint64 Handle = Runtime->RegisterListener(
		Tag,
		FSignalBusPublishOptions::StaticStruct(),
		[&CallbackCount](const FGameplayTag ActualTopic, const UScriptStruct* StructType, const void* PayloadBytes)
		{
			(void)ActualTopic;
			(void)StructType;
			(void)PayloadBytes;
			++CallbackCount;
		},
		FSignalBusListenOptions(),
		0.0);

	TestNotEqual(TEXT("Listener registration returns a valid handle."), Handle, uint64(0));

	Runtime->Shutdown();

	const FSignalBusPublishOptions Payload = MakePayload(401.0f);
	TestFalse(TEXT("PublishSync returns false after shutdown."), Runtime->PublishSync(Tag, FSignalBusPublishOptions::StaticStruct(), &Payload, FSignalBusPublishOptions(), 1.0));
	TestFalse(TEXT("EnqueueAsync returns false after shutdown."), Runtime->EnqueueAsync(Tag, FSignalBusPublishOptions::StaticStruct(), &Payload, FSignalBusPublishOptions()));

	Runtime->FlushAsync(2.0);
	TestEqual(TEXT("No callbacks occur after shutdown."), CallbackCount, 0);

	return true;
}

#endif
