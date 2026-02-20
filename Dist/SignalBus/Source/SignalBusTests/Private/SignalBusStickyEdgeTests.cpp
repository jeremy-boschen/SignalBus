// Copyright Epic Games, Inc. All Rights Reserved.

#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "SignalBus/SignalBusRuntime.h"
#include "SignalBus/SignalBusTypes.h"
#include "SignalBusTestHelpers.h"

using namespace SignalBusTestHelpers;

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSignalBusStickyLatestOverwriteTest,
	"SignalBus.Sticky.MultipleWritesBeforeBind.ReplaysLatestOnly",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSignalBusStickyLatestOverwriteTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	const FGameplayTag StickyTag = RequireTag(*this, TEXT("SignalBus.Test.Sticky.Overwrite"));
	if (!StickyTag.IsValid())
	{
		return false;
	}

	const TSharedRef<FSignalBusRuntime, ESPMode::ThreadSafe> Runtime = MakeShared<FSignalBusRuntime, ESPMode::ThreadSafe>(TWeakObjectPtr<UWorld>(), FSignalBusRuntimeConfig());

	const FSignalBusPublishOptions StickyWriteOptions = MakePublishOptions(/*bWriteSticky=*/true, /*StickyTTLSeconds=*/30.0f);
	const FSignalBusPublishOptions FirstPayload = MakePayload(1.0f);
	const FSignalBusPublishOptions SecondPayload = MakePayload(2.0f);

	TestTrue(TEXT("First sticky write succeeds."), Runtime->PublishSync(StickyTag, FSignalBusPublishOptions::StaticStruct(), &FirstPayload, StickyWriteOptions, 10.0));
	TestTrue(TEXT("Second sticky write succeeds."), Runtime->PublishSync(StickyTag, FSignalBusPublishOptions::StaticStruct(), &SecondPayload, StickyWriteOptions, 11.0));

	FSignalBusListenOptions ReplayOptions;
	ReplayOptions.bReplayStickyOnBind = true;

	int32 ReplayCount = 0;
	float ReplayedMarker = 0.0f;
	const uint64 Handle = Runtime->RegisterListener(
		StickyTag,
		FSignalBusPublishOptions::StaticStruct(),
		[&ReplayCount, &ReplayedMarker](const FGameplayTag ActualTopic, const UScriptStruct* StructType, const void* PayloadBytes)
		{
			(void)ActualTopic;
			(void)StructType;
			++ReplayCount;
			ReplayedMarker = ReadMarker(PayloadBytes);
		},
		ReplayOptions,
		12.0);

	TestNotEqual(TEXT("Replay listener handle is valid."), Handle, uint64(0));
	TestEqual(TEXT("Exactly one sticky payload is replayed."), ReplayCount, 1);
	TestEqual(TEXT("Latest sticky payload value is replayed."), ReplayedMarker, 2.0f);

	Runtime->UnregisterListener(Handle);
	Runtime->Shutdown();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSignalBusStickyOverwriteExpiryTest,
	"SignalBus.Sticky.OverwriteThenExpire.NoReplayAfterTTL",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSignalBusStickyOverwriteExpiryTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	const FGameplayTag StickyTag = RequireTag(*this, TEXT("SignalBus.Test.Sticky.Overwrite"));
	if (!StickyTag.IsValid())
	{
		return false;
	}

	const TSharedRef<FSignalBusRuntime, ESPMode::ThreadSafe> Runtime = MakeShared<FSignalBusRuntime, ESPMode::ThreadSafe>(TWeakObjectPtr<UWorld>(), FSignalBusRuntimeConfig());

	const FSignalBusPublishOptions LongLivedOptions = MakePublishOptions(/*bWriteSticky=*/true, /*StickyTTLSeconds=*/10.0f);
	const FSignalBusPublishOptions ShortLivedOptions = MakePublishOptions(/*bWriteSticky=*/true, /*StickyTTLSeconds=*/2.0f);

	const FSignalBusPublishOptions FirstPayload = MakePayload(100.0f);
	const FSignalBusPublishOptions SecondPayload = MakePayload(200.0f);

	TestTrue(TEXT("First sticky write succeeds."), Runtime->PublishSync(StickyTag, FSignalBusPublishOptions::StaticStruct(), &FirstPayload, LongLivedOptions, 10.0));
	TestTrue(TEXT("Second sticky write overwrites first sticky payload."), Runtime->PublishSync(StickyTag, FSignalBusPublishOptions::StaticStruct(), &SecondPayload, ShortLivedOptions, 12.0));

	FSignalBusListenOptions ReplayOptions;
	ReplayOptions.bReplayStickyOnBind = true;

	int32 ReplayCount = 0;
	const uint64 Handle = Runtime->RegisterListener(
		StickyTag,
		FSignalBusPublishOptions::StaticStruct(),
		[&ReplayCount](const FGameplayTag ActualTopic, const UScriptStruct* StructType, const void* PayloadBytes)
		{
			(void)ActualTopic;
			(void)StructType;
			(void)PayloadBytes;
			++ReplayCount;
		},
		ReplayOptions,
		15.0);

	TestNotEqual(TEXT("Replay listener handle is valid."), Handle, uint64(0));
	TestEqual(TEXT("Expired overwritten sticky payload is not replayed."), ReplayCount, 0);

	Runtime->UnregisterListener(Handle);
	Runtime->Shutdown();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSignalBusStickyPartialReplayTest,
	"SignalBus.Sticky.PartialReplay.ReceivesChildStickySet",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSignalBusStickyPartialReplayTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	const FGameplayTag RootTag = RequireTag(*this, TEXT("SignalBus.Test.Route.Deep.A"));
	const FGameplayTag ChildATag = RequireTag(*this, TEXT("SignalBus.Test.Route.Deep.A.B"));
	const FGameplayTag ChildBTag = RequireTag(*this, TEXT("SignalBus.Test.Route.Deep.A.B.C"));
	if (!RootTag.IsValid() || !ChildATag.IsValid() || !ChildBTag.IsValid())
	{
		return false;
	}

	const TSharedRef<FSignalBusRuntime, ESPMode::ThreadSafe> Runtime = MakeShared<FSignalBusRuntime, ESPMode::ThreadSafe>(TWeakObjectPtr<UWorld>(), FSignalBusRuntimeConfig());

	const FSignalBusPublishOptions StickyWriteOptions = MakePublishOptions(/*bWriteSticky=*/true, /*StickyTTLSeconds=*/30.0f);
	const FSignalBusPublishOptions ChildAPayload = MakePayload(11.0f);
	const FSignalBusPublishOptions ChildBPayload = MakePayload(22.0f);

	TestTrue(TEXT("Child A sticky write succeeds."), Runtime->PublishSync(ChildATag, FSignalBusPublishOptions::StaticStruct(), &ChildAPayload, StickyWriteOptions, 10.0));
	TestTrue(TEXT("Child B sticky write succeeds."), Runtime->PublishSync(ChildBTag, FSignalBusPublishOptions::StaticStruct(), &ChildBPayload, StickyWriteOptions, 11.0));

	FSignalBusListenOptions ReplayPartialOptions;
	ReplayPartialOptions.bReplayStickyOnBind = true;
	ReplayPartialOptions.MatchType = ESignalBusMatchType::Partial;

	int32 ReplayCount = 0;
	TSet<int32> ReplayMarkers;

	const uint64 Handle = Runtime->RegisterListener(
		RootTag,
		FSignalBusPublishOptions::StaticStruct(),
		[&ReplayCount, &ReplayMarkers](const FGameplayTag ActualTopic, const UScriptStruct* StructType, const void* PayloadBytes)
		{
			(void)ActualTopic;
			(void)StructType;
			++ReplayCount;
			ReplayMarkers.Add(FMath::RoundToInt(ReadMarker(PayloadBytes)));
		},
		ReplayPartialOptions,
		12.0);

	TestNotEqual(TEXT("Partial replay listener handle is valid."), Handle, uint64(0));
	TestEqual(TEXT("Partial sticky replay returns one payload per matching sticky topic."), ReplayCount, 2);
	TestEqual(TEXT("Partial sticky replay contains both child sticky payloads."), ReplayMarkers.Num(), 2);
	TestTrue(TEXT("Partial replay includes child A marker."), ReplayMarkers.Contains(11));
	TestTrue(TEXT("Partial replay includes child B marker."), ReplayMarkers.Contains(22));

	Runtime->UnregisterListener(Handle);
	Runtime->Shutdown();
	return true;
}

#endif
