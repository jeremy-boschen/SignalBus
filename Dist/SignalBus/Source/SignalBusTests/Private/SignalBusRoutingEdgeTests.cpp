// Copyright Epic Games, Inc. All Rights Reserved.

#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "SignalBus/SignalBusRuntime.h"
#include "SignalBus/SignalBusTypes.h"
#include "SignalBusTestHelpers.h"

using namespace SignalBusTestHelpers;

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSignalBusDeepHierarchyRoutingTest,
	"SignalBus.Route.DeepHierarchy.PartialBubbleAcrossParents",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSignalBusDeepHierarchyRoutingTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	const FGameplayTag RootTag = RequireTag(*this, TEXT("SignalBus.Test.Route.Deep.A"));
	const FGameplayTag ParentTag = RequireTag(*this, TEXT("SignalBus.Test.Route.Deep.A.B"));
	const FGameplayTag LeafTag = RequireTag(*this, TEXT("SignalBus.Test.Route.Deep.A.B.C"));
	if (!RootTag.IsValid() || !ParentTag.IsValid() || !LeafTag.IsValid())
	{
		return false;
	}

	const TSharedRef<FSignalBusRuntime, ESPMode::ThreadSafe> Runtime = MakeShared<FSignalBusRuntime, ESPMode::ThreadSafe>(TWeakObjectPtr<UWorld>(), FSignalBusRuntimeConfig());

	int32 ExactCalls = 0;
	int32 ParentPartialCalls = 0;
	int32 RootPartialCalls = 0;

	const uint64 ExactHandle = Runtime->RegisterListener(
		LeafTag,
		FSignalBusPublishOptions::StaticStruct(),
		[this, LeafTag, &ExactCalls](const FGameplayTag ActualTopic, const UScriptStruct* StructType, const void* PayloadBytes)
		{
			(void)PayloadBytes;
			++ExactCalls;
			TestTrue(TEXT("Exact listener receives expected payload struct."), StructType == FSignalBusPublishOptions::StaticStruct());
			TestTrue(TEXT("Exact listener receives expected leaf topic."), ActualTopic == LeafTag);
		},
		FSignalBusListenOptions(),
		0.0);

	FSignalBusListenOptions PartialOptions;
	PartialOptions.MatchType = ESignalBusMatchType::Partial;

	const uint64 ParentPartialHandle = Runtime->RegisterListener(
		ParentTag,
		FSignalBusPublishOptions::StaticStruct(),
		[&ParentPartialCalls](const FGameplayTag ActualTopic, const UScriptStruct* StructType, const void* PayloadBytes)
		{
			(void)ActualTopic;
			(void)StructType;
			(void)PayloadBytes;
			++ParentPartialCalls;
		},
		PartialOptions,
		0.0);

	const uint64 RootPartialHandle = Runtime->RegisterListener(
		RootTag,
		FSignalBusPublishOptions::StaticStruct(),
		[&RootPartialCalls](const FGameplayTag ActualTopic, const UScriptStruct* StructType, const void* PayloadBytes)
		{
			(void)ActualTopic;
			(void)StructType;
			(void)PayloadBytes;
			++RootPartialCalls;
		},
		PartialOptions,
		0.0);

	const FSignalBusPublishOptions Payload = MakePayload(101.0f);
	TestTrue(TEXT("Deep leaf publish succeeds."), Runtime->PublishSync(LeafTag, FSignalBusPublishOptions::StaticStruct(), &Payload, FSignalBusPublishOptions(), 1.0));

	TestEqual(TEXT("Exact leaf listener receives message."), ExactCalls, 1);
	TestEqual(TEXT("Intermediate parent partial listener receives message."), ParentPartialCalls, 1);
	TestEqual(TEXT("Root partial listener receives message."), RootPartialCalls, 1);

	Runtime->UnregisterListener(ExactHandle);
	Runtime->UnregisterListener(ParentPartialHandle);
	Runtime->UnregisterListener(RootPartialHandle);
	Runtime->Shutdown();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSignalBusMixedExactPartialRoutingTest,
	"SignalBus.Route.MixedExactAndPartial.OnlyMatchingListenersFire",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSignalBusMixedExactPartialRoutingTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	const FGameplayTag RootTag = RequireTag(*this, TEXT("SignalBus.Test.Route.Deep.A"));
	const FGameplayTag LeafTag = RequireTag(*this, TEXT("SignalBus.Test.Route.Deep.A.B.C"));
	const FGameplayTag SiblingTag = RequireTag(*this, TEXT("SignalBus.Test.Route.Deep.A.Other"));
	if (!RootTag.IsValid() || !LeafTag.IsValid() || !SiblingTag.IsValid())
	{
		return false;
	}

	const TSharedRef<FSignalBusRuntime, ESPMode::ThreadSafe> Runtime = MakeShared<FSignalBusRuntime, ESPMode::ThreadSafe>(TWeakObjectPtr<UWorld>(), FSignalBusRuntimeConfig());

	int32 LeafExactCalls = 0;
	int32 SiblingExactCalls = 0;
	int32 RootPartialCalls = 0;

	const uint64 LeafHandle = Runtime->RegisterListener(
		LeafTag,
		FSignalBusPublishOptions::StaticStruct(),
		[&LeafExactCalls](const FGameplayTag ActualTopic, const UScriptStruct* StructType, const void* PayloadBytes)
		{
			(void)ActualTopic;
			(void)StructType;
			(void)PayloadBytes;
			++LeafExactCalls;
		},
		FSignalBusListenOptions(),
		0.0);

	const uint64 SiblingHandle = Runtime->RegisterListener(
		SiblingTag,
		FSignalBusPublishOptions::StaticStruct(),
		[&SiblingExactCalls](const FGameplayTag ActualTopic, const UScriptStruct* StructType, const void* PayloadBytes)
		{
			(void)ActualTopic;
			(void)StructType;
			(void)PayloadBytes;
			++SiblingExactCalls;
		},
		FSignalBusListenOptions(),
		0.0);

	FSignalBusListenOptions PartialOptions;
	PartialOptions.MatchType = ESignalBusMatchType::Partial;

	const uint64 RootPartialHandle = Runtime->RegisterListener(
		RootTag,
		FSignalBusPublishOptions::StaticStruct(),
		[&RootPartialCalls](const FGameplayTag ActualTopic, const UScriptStruct* StructType, const void* PayloadBytes)
		{
			(void)ActualTopic;
			(void)StructType;
			(void)PayloadBytes;
			++RootPartialCalls;
		},
		PartialOptions,
		0.0);

	const FSignalBusPublishOptions Payload = MakePayload(102.0f);
	TestTrue(TEXT("Leaf publish succeeds."), Runtime->PublishSync(LeafTag, FSignalBusPublishOptions::StaticStruct(), &Payload, FSignalBusPublishOptions(), 1.0));

	TestEqual(TEXT("Leaf exact listener fires once."), LeafExactCalls, 1);
	TestEqual(TEXT("Root partial listener fires once."), RootPartialCalls, 1);
	TestEqual(TEXT("Sibling exact listener does not fire."), SiblingExactCalls, 0);

	Runtime->UnregisterListener(LeafHandle);
	Runtime->UnregisterListener(SiblingHandle);
	Runtime->UnregisterListener(RootPartialHandle);
	Runtime->Shutdown();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSignalBusHighFanoutRoutingTest,
	"SignalBus.Route.HighFanout.PartialSubscriptionScale",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSignalBusHighFanoutRoutingTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	const FGameplayTag RootTag = RequireTag(*this, TEXT("SignalBus.Test.Route.Deep.A"));
	const FGameplayTag LeafTag = RequireTag(*this, TEXT("SignalBus.Test.Route.Deep.A.B.C"));
	if (!RootTag.IsValid() || !LeafTag.IsValid())
	{
		return false;
	}

	const TSharedRef<FSignalBusRuntime, ESPMode::ThreadSafe> Runtime = MakeShared<FSignalBusRuntime, ESPMode::ThreadSafe>(TWeakObjectPtr<UWorld>(), FSignalBusRuntimeConfig());

	FSignalBusListenOptions PartialOptions;
	PartialOptions.MatchType = ESignalBusMatchType::Partial;

	const int32 ListenerCount = 64;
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

	const FSignalBusPublishOptions Payload = MakePayload(103.0f);
	TestTrue(TEXT("Leaf publish succeeds under fan-out load."), Runtime->PublishSync(LeafTag, FSignalBusPublishOptions::StaticStruct(), &Payload, FSignalBusPublishOptions(), 1.0));
	TestEqual(TEXT("All partial listeners receive one callback."), CallbackCount, ListenerCount);

	for (const uint64 Handle : Handles)
	{
		Runtime->UnregisterListener(Handle);
	}

	Runtime->Shutdown();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSignalBusInvalidInputRoutingTest,
	"SignalBus.Route.InvalidInputs.RejectedWithoutDispatch",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSignalBusInvalidInputRoutingTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	const FGameplayTag ValidTag = RequireTag(*this, TEXT("SignalBus.Test.Route.Deep.A.B.C"));
	if (!ValidTag.IsValid())
	{
		return false;
	}

	const TSharedRef<FSignalBusRuntime, ESPMode::ThreadSafe> Runtime = MakeShared<FSignalBusRuntime, ESPMode::ThreadSafe>(TWeakObjectPtr<UWorld>(), FSignalBusRuntimeConfig());

	int32 CallbackCount = 0;
	const uint64 Handle = Runtime->RegisterListener(
		ValidTag,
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

	const FSignalBusPublishOptions Payload = MakePayload(104.0f);

	TestFalse(TEXT("PublishSync rejects invalid topic."), Runtime->PublishSync(FGameplayTag(), FSignalBusPublishOptions::StaticStruct(), &Payload, FSignalBusPublishOptions(), 1.0));
	TestFalse(TEXT("PublishSync rejects null struct type."), Runtime->PublishSync(ValidTag, nullptr, &Payload, FSignalBusPublishOptions(), 1.0));
	TestFalse(TEXT("PublishSync rejects null payload bytes."), Runtime->PublishSync(ValidTag, FSignalBusPublishOptions::StaticStruct(), nullptr, FSignalBusPublishOptions(), 1.0));

	TestFalse(TEXT("EnqueueAsync rejects invalid topic."), Runtime->EnqueueAsync(FGameplayTag(), FSignalBusPublishOptions::StaticStruct(), &Payload, FSignalBusPublishOptions()));
	TestFalse(TEXT("EnqueueAsync rejects null struct type."), Runtime->EnqueueAsync(ValidTag, nullptr, &Payload, FSignalBusPublishOptions()));
	TestFalse(TEXT("EnqueueAsync rejects null payload bytes."), Runtime->EnqueueAsync(ValidTag, FSignalBusPublishOptions::StaticStruct(), nullptr, FSignalBusPublishOptions()));

	TestEqual(TEXT("No listener callbacks fire for invalid input operations."), CallbackCount, 0);

	Runtime->UnregisterListener(Handle);
	Runtime->Shutdown();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSignalBusPayloadTypeMismatchTest,
	"SignalBus.Route.PayloadTypeMismatch.ListenerNotInvoked",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSignalBusPayloadTypeMismatchTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	const FGameplayTag Tag = RequireTag(*this, TEXT("SignalBus.Test.Route.Deep.A.B.C"));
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

	const FSignalBusListenOptions WrongPayload;
	AddExpectedError(TEXT("SignalBus struct mismatch on topic"), EAutomationExpectedErrorFlags::Contains, 1);
	TestTrue(
		TEXT("Publish succeeds, but mismatched listener callback should be skipped."),
		Runtime->PublishSync(Tag, FSignalBusListenOptions::StaticStruct(), &WrongPayload, FSignalBusPublishOptions(), 1.0));

	TestEqual(TEXT("Listener callback is not invoked on payload type mismatch."), CallbackCount, 0);

	Runtime->UnregisterListener(Handle);
	Runtime->Shutdown();
	return true;
}

#endif
