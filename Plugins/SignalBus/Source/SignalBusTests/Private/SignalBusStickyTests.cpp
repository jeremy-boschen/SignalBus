// Copyright Epic Games, Inc. All Rights Reserved.

#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "SignalBus/SignalBusRuntime.h"
#include "SignalBus/SignalBusTypes.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSignalBusStickyReplayAndTTLTest,
	"SignalBus.Sticky.ReplayAndTTL",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSignalBusStickyReplayAndTTLTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	const FGameplayTag StickyTag = FGameplayTag::RequestGameplayTag(FName(TEXT("SignalBus.Test.Sticky")), false);
	TestTrue(TEXT("Sticky gameplay tag is registered."), StickyTag.IsValid());
	if (!StickyTag.IsValid())
	{
		return false;
	}

	FSignalBusRuntimeConfig Config;
	TSharedRef<FSignalBusRuntime, ESPMode::ThreadSafe> Runtime = MakeShared<FSignalBusRuntime, ESPMode::ThreadSafe>(TWeakObjectPtr<UWorld>(), Config);

	FSignalBusPublishOptions StickyPayload;
	StickyPayload.StickyTTLSeconds = 5.0f;

	FSignalBusPublishOptions PublishOptions;
	PublishOptions.bWriteSticky = true;
	PublishOptions.StickyTTLSeconds = 5.0f;

	const bool bPublished = Runtime->PublishSync(
		StickyTag,
		FSignalBusPublishOptions::StaticStruct(),
		&StickyPayload,
		PublishOptions,
		10.0);
	TestTrue(TEXT("Sticky publish succeeds."), bPublished);

	FSignalBusListenOptions ReplayOptions;
	ReplayOptions.bReplayStickyOnBind = true;

	int32 ReplayBeforeExpiryCount = 0;
	float ReplayBeforeExpiryTTL = 0.0f;

	const uint64 ReplayBeforeExpiryHandle = Runtime->RegisterListener(
		StickyTag,
		FSignalBusPublishOptions::StaticStruct(),
		[&ReplayBeforeExpiryCount, &ReplayBeforeExpiryTTL](const FGameplayTag ActualTopic, const UScriptStruct* StructType, const void* PayloadBytes)
		{
			(void)ActualTopic;
			(void)StructType;
			const FSignalBusPublishOptions* Payload = static_cast<const FSignalBusPublishOptions*>(PayloadBytes);
			++ReplayBeforeExpiryCount;
			ReplayBeforeExpiryTTL = Payload->StickyTTLSeconds;
		},
		ReplayOptions,
		12.0);

	TestNotEqual(TEXT("Replay listener registration returns a valid handle."), ReplayBeforeExpiryHandle, uint64(0));
	TestEqual(TEXT("Sticky replay occurs before expiration."), ReplayBeforeExpiryCount, 1);
	TestEqual(TEXT("Replayed sticky payload retains original data."), ReplayBeforeExpiryTTL, 5.0f);

	int32 ReplayAfterExpiryCount = 0;

	const uint64 ReplayAfterExpiryHandle = Runtime->RegisterListener(
		StickyTag,
		FSignalBusPublishOptions::StaticStruct(),
		[&ReplayAfterExpiryCount](const FGameplayTag ActualTopic, const UScriptStruct* StructType, const void* PayloadBytes)
		{
			(void)ActualTopic;
			(void)StructType;
			(void)PayloadBytes;
			++ReplayAfterExpiryCount;
		},
		ReplayOptions,
		16.0);

	TestNotEqual(TEXT("Post-expiry listener registration returns a valid handle."), ReplayAfterExpiryHandle, uint64(0));
	TestEqual(TEXT("Expired sticky payload is not replayed."), ReplayAfterExpiryCount, 0);

	Runtime->UnregisterListener(ReplayBeforeExpiryHandle);
	Runtime->UnregisterListener(ReplayAfterExpiryHandle);
	Runtime->Shutdown();

	return true;
}

#endif
