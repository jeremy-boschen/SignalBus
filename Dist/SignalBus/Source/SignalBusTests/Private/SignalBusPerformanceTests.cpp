// Copyright Epic Games, Inc. All Rights Reserved.

#if WITH_DEV_AUTOMATION_TESTS

#include "Engine/World.h"
#include "HAL/PlatformTime.h"
#include "Misc/AutomationTest.h"
#include "SignalBus/SignalBusRuntime.h"
#include "SignalBus/SignalBusTypes.h"
#include "SignalBusTestHelpers.h"
#include "UObject/Package.h"
#include "UObject/UObjectGlobals.h"

using namespace SignalBusTestHelpers;

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSignalBusPerfHighFanoutDispatchTimeTest,
	"SignalBus.Perf.HighFanoutDispatchTime",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::PerfFilter)

bool FSignalBusPerfHighFanoutDispatchTimeTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	const FGameplayTag RootTag = RequireTag(*this, TEXT("SignalBus.Test.Route.Deep.A"));
	const FGameplayTag LeafTag = RequireTag(*this, TEXT("SignalBus.Test.Route.Deep.A.B.C"));
	if (!RootTag.IsValid() || !LeafTag.IsValid())
	{
		return false;
	}

	const TSharedRef<FSignalBusRuntime, ESPMode::ThreadSafe> Runtime = MakeShared<FSignalBusRuntime, ESPMode::ThreadSafe>(TWeakObjectPtr<UWorld>(), FSignalBusRuntimeConfig());

	constexpr int32 ListenerCount = 128;
	constexpr int32 PublishCount = 1000;

	FSignalBusListenOptions PartialOptions;
	PartialOptions.MatchType = ESignalBusMatchType::Partial;

	int32 CallbackCount = 0;
	TArray<uint64> Handles;
	Handles.Reserve(ListenerCount);

	for (int32 Index = 0; Index < ListenerCount; ++Index)
	{
		const uint64 Handle = Runtime->RegisterListener(
			RootTag,
			FSignalBusPublishOptions::StaticStruct(),
			[&CallbackCount](const FGameplayTag ActualTopic, const UScriptStruct* StructType, const void* PayloadBytes)
			{
				(void)ActualTopic;
				(void)StructType;
				(void)PayloadBytes;
				++CallbackCount;
			},
			PartialOptions,
			0.0);
		Handles.Add(Handle);
	}

	const FSignalBusPublishOptions Payload = MakePayload(1.0f);

	// One warm-up publish avoids first-measurement skew.
	TestTrue(TEXT("Warm-up sync publish succeeds."), Runtime->PublishSync(LeafTag, FSignalBusPublishOptions::StaticStruct(), &Payload, FSignalBusPublishOptions(), 0.0));
	CallbackCount = 0;

	const double StartSeconds = FPlatformTime::Seconds();
	for (int32 PublishIndex = 0; PublishIndex < PublishCount; ++PublishIndex)
	{
		const bool bPublished = Runtime->PublishSync(LeafTag, FSignalBusPublishOptions::StaticStruct(), &Payload, FSignalBusPublishOptions(), static_cast<double>(PublishIndex + 1));
		if (!bPublished)
		{
			AddError(TEXT("Sync publish unexpectedly failed in perf dispatch loop."));
			break;
		}
	}
	const double ElapsedMs = (FPlatformTime::Seconds() - StartSeconds) * 1000.0;

	const int32 ExpectedCallbacks = ListenerCount * PublishCount;
	TestEqual(TEXT("High-fanout sync dispatch callback count is exact."), CallbackCount, ExpectedCallbacks);
	TestTrue(TEXT("High-fanout sync dispatch stays within sanity perf budget."), ElapsedMs < 8000.0);

	for (const uint64 Handle : Handles)
	{
		Runtime->UnregisterListener(Handle);
	}
	Runtime->Shutdown();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSignalBusPerfAsyncQueueThroughputTest,
	"SignalBus.Perf.AsyncQueueThroughput",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::PerfFilter)

bool FSignalBusPerfAsyncQueueThroughputTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	const FGameplayTag Tag = RequireTag(*this, TEXT("SignalBus.Test.Async"));
	if (!Tag.IsValid())
	{
		return false;
	}

	UWorld* StubWorld = NewObject<UWorld>(GetTransientPackage(), NAME_None, RF_Transient);
	TestNotNull(TEXT("A stub world is available for async perf flush."), StubWorld);
	if (StubWorld == nullptr)
	{
		return false;
	}

	FSignalBusRuntimeConfig Config;
	Config.AsyncGlobalQueueCap = 50000;
	Config.AsyncPerTopicQueueCap = 50000;
	Config.MaxAsyncMessagesPerFlush = 0;
	Config.MaxAsyncFlushTimeMs = 0.0f;

	const TSharedRef<FSignalBusRuntime, ESPMode::ThreadSafe> Runtime = MakeShared<FSignalBusRuntime, ESPMode::ThreadSafe>(MakeWeakObjectPtr(StubWorld), Config);

	constexpr int32 MessageCount = 20000;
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

	int32 FailedEnqueues = 0;
	const double EnqueueStartSeconds = FPlatformTime::Seconds();
	for (int32 Index = 0; Index < MessageCount; ++Index)
	{
		const FSignalBusPublishOptions Payload = MakePayload(static_cast<float>(Index));
		if (!Runtime->EnqueueAsync(Tag, FSignalBusPublishOptions::StaticStruct(), &Payload, FSignalBusPublishOptions()))
		{
			++FailedEnqueues;
		}
	}
	const double EnqueueElapsedMs = (FPlatformTime::Seconds() - EnqueueStartSeconds) * 1000.0;

	const double FlushStartSeconds = FPlatformTime::Seconds();
	Runtime->FlushAsync(1.0);
	const double FlushElapsedMs = (FPlatformTime::Seconds() - FlushStartSeconds) * 1000.0;

	TestEqual(TEXT("Async throughput perf test enqueues all messages without drops."), FailedEnqueues, 0);
	TestEqual(TEXT("Async throughput perf test dispatches every enqueued message."), CallbackCount, MessageCount);
	TestTrue(TEXT("Async enqueue throughput stays within sanity budget."), EnqueueElapsedMs < 10000.0);
	TestTrue(TEXT("Async flush throughput stays within sanity budget."), FlushElapsedMs < 10000.0);

	Runtime->UnregisterListener(Handle);
	Runtime->Shutdown();
	return true;
}

#endif
