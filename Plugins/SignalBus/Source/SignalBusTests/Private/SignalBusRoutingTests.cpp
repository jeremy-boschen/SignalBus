// Copyright Epic Games, Inc. All Rights Reserved.

#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "SignalBus/SignalBusRuntime.h"
#include "SignalBus/SignalBusTypes.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSignalBusSyncRoutingTest,
	"SignalBus.Sync.ExactAndPartialRouting",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSignalBusSyncRoutingTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	const FGameplayTag SyncRootTag = FGameplayTag::RequestGameplayTag(FName(TEXT("SignalBus.Test.Sync")), false);
	const FGameplayTag SyncChildTag = FGameplayTag::RequestGameplayTag(FName(TEXT("SignalBus.Test.Sync.Child")), false);
	TestTrue(TEXT("Sync root gameplay tag is registered."), SyncRootTag.IsValid());
	TestTrue(TEXT("Sync child gameplay tag is registered."), SyncChildTag.IsValid());
	if (!SyncRootTag.IsValid() || !SyncChildTag.IsValid())
	{
		return false;
	}

	FSignalBusRuntimeConfig Config;
	TSharedRef<FSignalBusRuntime, ESPMode::ThreadSafe> Runtime = MakeShared<FSignalBusRuntime, ESPMode::ThreadSafe>(TWeakObjectPtr<UWorld>(), Config);

	int32 ExactCallCount = 0;
	int32 PartialCallCount = 0;
	float SeenTTLSeconds = 0.0f;

	const uint64 ExactHandle = Runtime->RegisterListener(
		SyncChildTag,
		FSignalBusPublishOptions::StaticStruct(),
		[this, SyncChildTag, &ExactCallCount, &SeenTTLSeconds](const FGameplayTag ActualTopic, const UScriptStruct* StructType, const void* PayloadBytes)
		{
			++ExactCallCount;
			TestTrue(TEXT("Exact listener receives published topic."), ActualTopic == SyncChildTag);
			TestTrue(TEXT("Exact listener receives expected payload struct."), StructType == FSignalBusPublishOptions::StaticStruct());

			const FSignalBusPublishOptions* Payload = static_cast<const FSignalBusPublishOptions*>(PayloadBytes);
			SeenTTLSeconds = Payload->StickyTTLSeconds;
		},
		FSignalBusListenOptions(),
		0.0);

	FSignalBusListenOptions PartialListenOptions;
	PartialListenOptions.MatchType = ESignalBusMatchType::Partial;

	const uint64 PartialHandle = Runtime->RegisterListener(
		SyncRootTag,
		FSignalBusPublishOptions::StaticStruct(),
		[this, SyncChildTag, &PartialCallCount](const FGameplayTag ActualTopic, const UScriptStruct* StructType, const void* PayloadBytes)
		{
			(void)PayloadBytes;
			++PartialCallCount;
			TestTrue(TEXT("Partial listener receives child topic."), ActualTopic == SyncChildTag);
			TestTrue(TEXT("Partial listener receives expected payload struct."), StructType == FSignalBusPublishOptions::StaticStruct());
		},
		PartialListenOptions,
		0.0);

	TestNotEqual(TEXT("Exact listener registration returns a valid handle."), ExactHandle, uint64(0));
	TestNotEqual(TEXT("Partial listener registration returns a valid handle."), PartialHandle, uint64(0));

	FSignalBusPublishOptions Payload;
	Payload.StickyTTLSeconds = 3.5f;

	const bool bPublished = Runtime->PublishSync(
		SyncChildTag,
		FSignalBusPublishOptions::StaticStruct(),
		&Payload,
		FSignalBusPublishOptions(),
		1.0);

	TestTrue(TEXT("PublishSync succeeds with valid topic and payload."), bPublished);
	TestEqual(TEXT("Exact listener receives one callback."), ExactCallCount, 1);
	TestEqual(TEXT("Partial listener receives one callback."), PartialCallCount, 1);
	TestEqual(TEXT("Payload values are forwarded to listeners."), SeenTTLSeconds, 3.5f);

	Runtime->UnregisterListener(ExactHandle);
	Runtime->UnregisterListener(PartialHandle);
	Runtime->Shutdown();

	return true;
}

#endif
