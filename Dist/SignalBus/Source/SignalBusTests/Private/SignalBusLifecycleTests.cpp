// Copyright Epic Games, Inc. All Rights Reserved.

#if WITH_DEV_AUTOMATION_TESTS

#include "Engine/World.h"
#include "Misc/AutomationTest.h"
#include "SignalBus/SignalBusRuntime.h"
#include "SignalBus/SignalBusTypes.h"
#include "SignalBusTestHelpers.h"
#include "UObject/GarbageCollection.h"
#include "UObject/Package.h"
#include "UObject/UObjectGlobals.h"

using namespace SignalBusTestHelpers;

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSignalBusRegisterDuringDispatchTest,
	"SignalBus.Lifecycle.RegisterDuringDispatch.DeferredUntilPostDispatch",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSignalBusRegisterDuringDispatchTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	const FGameplayTag Tag = RequireTag(*this, TEXT("SignalBus.Test.Lifecycle"));
	if (!Tag.IsValid())
	{
		return false;
	}

	const TSharedRef<FSignalBusRuntime, ESPMode::ThreadSafe> Runtime = MakeShared<FSignalBusRuntime, ESPMode::ThreadSafe>(TWeakObjectPtr<UWorld>(), FSignalBusRuntimeConfig());

	int32 FirstListenerCalls = 0;
	int32 DeferredListenerCalls = 0;
	uint64 DeferredHandle = 0;

	const uint64 FirstHandle = Runtime->RegisterListener(
		Tag,
		FSignalBusPublishOptions::StaticStruct(),
		[this, Runtime, Tag, &FirstListenerCalls, &DeferredListenerCalls, &DeferredHandle](const FGameplayTag ActualTopic, const UScriptStruct* StructType, const void* PayloadBytes)
		{
			(void)PayloadBytes;
			++FirstListenerCalls;
			TestTrue(TEXT("First listener receives the expected topic."), ActualTopic == Tag);
			TestTrue(TEXT("First listener receives expected payload type."), StructType == FSignalBusPublishOptions::StaticStruct());

			if (FirstListenerCalls == 1)
			{
				DeferredHandle = Runtime->RegisterListener(
					Tag,
					FSignalBusPublishOptions::StaticStruct(),
					[this, Tag, &DeferredListenerCalls](const FGameplayTag DeferredTopic, const UScriptStruct* DeferredStructType, const void* DeferredPayload)
					{
						(void)DeferredPayload;
						++DeferredListenerCalls;
						TestTrue(TEXT("Deferred listener receives expected topic."), DeferredTopic == Tag);
						TestTrue(TEXT("Deferred listener receives expected payload type."), DeferredStructType == FSignalBusPublishOptions::StaticStruct());
					},
					FSignalBusListenOptions(),
					0.0);
			}
		},
		FSignalBusListenOptions(),
		0.0);

	TestNotEqual(TEXT("First listener registration returns a valid handle."), FirstHandle, uint64(0));

	const FSignalBusPublishOptions Payload = MakePayload(11.0f);
	TestTrue(TEXT("First publish succeeds."), Runtime->PublishSync(Tag, FSignalBusPublishOptions::StaticStruct(), &Payload, FSignalBusPublishOptions(), 1.0));
	TestEqual(TEXT("First listener called once on first publish."), FirstListenerCalls, 1);
	TestEqual(TEXT("Deferred listener is not called during current dispatch snapshot."), DeferredListenerCalls, 0);
	TestNotEqual(TEXT("Deferred listener registration completed during dispatch."), DeferredHandle, uint64(0));

	TestTrue(TEXT("Second publish succeeds."), Runtime->PublishSync(Tag, FSignalBusPublishOptions::StaticStruct(), &Payload, FSignalBusPublishOptions(), 2.0));
	TestEqual(TEXT("First listener called on second publish."), FirstListenerCalls, 2);
	TestEqual(TEXT("Deferred listener is active after dispatch completes."), DeferredListenerCalls, 1);

	Runtime->UnregisterListener(FirstHandle);
	Runtime->UnregisterListener(DeferredHandle);
	Runtime->Shutdown();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSignalBusUnregisterDuringDispatchTest,
	"SignalBus.Lifecycle.UnregisterDuringDispatch.DeferredRemoval",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSignalBusUnregisterDuringDispatchTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	const FGameplayTag Tag = RequireTag(*this, TEXT("SignalBus.Test.Lifecycle"));
	if (!Tag.IsValid())
	{
		return false;
	}

	const TSharedRef<FSignalBusRuntime, ESPMode::ThreadSafe> Runtime = MakeShared<FSignalBusRuntime, ESPMode::ThreadSafe>(TWeakObjectPtr<UWorld>(), FSignalBusRuntimeConfig());

	int32 FirstListenerCalls = 0;
	int32 RemovedListenerCalls = 0;
	uint64 RemovedHandle = 0;

	const uint64 FirstHandle = Runtime->RegisterListener(
		Tag,
		FSignalBusPublishOptions::StaticStruct(),
		[Runtime, &FirstListenerCalls, &RemovedHandle](const FGameplayTag ActualTopic, const UScriptStruct* StructType, const void* PayloadBytes)
		{
			(void)ActualTopic;
			(void)StructType;
			(void)PayloadBytes;
			++FirstListenerCalls;
			if (FirstListenerCalls == 1)
			{
				Runtime->UnregisterListener(RemovedHandle);
			}
		},
		FSignalBusListenOptions(),
		0.0);

	RemovedHandle = Runtime->RegisterListener(
		Tag,
		FSignalBusPublishOptions::StaticStruct(),
		[&RemovedListenerCalls](const FGameplayTag ActualTopic, const UScriptStruct* StructType, const void* PayloadBytes)
		{
			(void)ActualTopic;
			(void)StructType;
			(void)PayloadBytes;
			++RemovedListenerCalls;
		},
		FSignalBusListenOptions(),
		0.0);

	TestNotEqual(TEXT("First listener handle is valid."), FirstHandle, uint64(0));
	TestNotEqual(TEXT("Second listener handle is valid."), RemovedHandle, uint64(0));

	const FSignalBusPublishOptions Payload = MakePayload(21.0f);
	TestTrue(TEXT("First publish succeeds."), Runtime->PublishSync(Tag, FSignalBusPublishOptions::StaticStruct(), &Payload, FSignalBusPublishOptions(), 1.0));
	TestEqual(TEXT("First listener fired on initial publish."), FirstListenerCalls, 1);
	TestEqual(TEXT("Removed listener still fires during dispatch snapshot."), RemovedListenerCalls, 1);

	TestTrue(TEXT("Second publish succeeds."), Runtime->PublishSync(Tag, FSignalBusPublishOptions::StaticStruct(), &Payload, FSignalBusPublishOptions(), 2.0));
	TestEqual(TEXT("First listener still active."), FirstListenerCalls, 2);
	TestEqual(TEXT("Removed listener does not fire again."), RemovedListenerCalls, 1);

	Runtime->UnregisterListener(FirstHandle);
	Runtime->Shutdown();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSignalBusReentrantPublishTest,
	"SignalBus.Lifecycle.ReentrantPublish.NestedDispatchAllowedWithinDepth",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSignalBusReentrantPublishTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	const FGameplayTag ParentTag = RequireTag(*this, TEXT("SignalBus.Test.Lifecycle"));
	const FGameplayTag ReentrantTag = RequireTag(*this, TEXT("SignalBus.Test.Lifecycle.Reentrant"));
	if (!ParentTag.IsValid() || !ReentrantTag.IsValid())
	{
		return false;
	}

	const TSharedRef<FSignalBusRuntime, ESPMode::ThreadSafe> Runtime = MakeShared<FSignalBusRuntime, ESPMode::ThreadSafe>(TWeakObjectPtr<UWorld>(), FSignalBusRuntimeConfig());
	int32 ParentCalls = 0;
	int32 ReentrantCalls = 0;

	const uint64 ReentrantHandle = Runtime->RegisterListener(
		ReentrantTag,
		FSignalBusPublishOptions::StaticStruct(),
		[&ReentrantCalls](const FGameplayTag ActualTopic, const UScriptStruct* StructType, const void* PayloadBytes)
		{
			(void)ActualTopic;
			(void)StructType;
			(void)PayloadBytes;
			++ReentrantCalls;
		},
		FSignalBusListenOptions(),
		0.0);

	const uint64 ParentHandle = Runtime->RegisterListener(
		ParentTag,
		FSignalBusPublishOptions::StaticStruct(),
		[Runtime, ReentrantTag, &ParentCalls](const FGameplayTag ActualTopic, const UScriptStruct* StructType, const void* PayloadBytes)
		{
			(void)ActualTopic;
			(void)StructType;
			(void)PayloadBytes;
			++ParentCalls;

			const FSignalBusPublishOptions NestedPayload = MakePayload(99.0f);
			Runtime->PublishSync(ReentrantTag, FSignalBusPublishOptions::StaticStruct(), &NestedPayload, FSignalBusPublishOptions(), 1.0);
		},
		FSignalBusListenOptions(),
		0.0);

	TestNotEqual(TEXT("Parent listener handle is valid."), ParentHandle, uint64(0));
	TestNotEqual(TEXT("Reentrant listener handle is valid."), ReentrantHandle, uint64(0));

	const FSignalBusPublishOptions InitialPayload = MakePayload(31.0f);
	TestTrue(TEXT("Initial publish succeeds."), Runtime->PublishSync(ParentTag, FSignalBusPublishOptions::StaticStruct(), &InitialPayload, FSignalBusPublishOptions(), 1.0));
	TestEqual(TEXT("Parent listener called once."), ParentCalls, 1);
	TestEqual(TEXT("Nested publish listener called once."), ReentrantCalls, 1);

	Runtime->UnregisterListener(ParentHandle);
	Runtime->UnregisterListener(ReentrantHandle);
	Runtime->Shutdown();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSignalBusDispatchDepthGuardTest,
	"SignalBus.Lifecycle.DispatchDepthGuard.DropsWhenExceeded",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSignalBusDispatchDepthGuardTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	const FGameplayTag Tag = RequireTag(*this, TEXT("SignalBus.Test.Lifecycle.Reentrant"));
	if (!Tag.IsValid())
	{
		return false;
	}

	FSignalBusRuntimeConfig Config;
	Config.MaxDispatchDepth = 2;
	const TSharedRef<FSignalBusRuntime, ESPMode::ThreadSafe> Runtime = MakeShared<FSignalBusRuntime, ESPMode::ThreadSafe>(TWeakObjectPtr<UWorld>(), Config);

	int32 CallbackCount = 0;

	const uint64 Handle = Runtime->RegisterListener(
		Tag,
		FSignalBusPublishOptions::StaticStruct(),
		[Runtime, Tag, &CallbackCount](const FGameplayTag ActualTopic, const UScriptStruct* StructType, const void* PayloadBytes)
		{
			(void)ActualTopic;
			(void)StructType;
			(void)PayloadBytes;
			++CallbackCount;

			if (CallbackCount < 10)
			{
				const FSignalBusPublishOptions Payload = MakePayload(static_cast<float>(CallbackCount));
				Runtime->PublishSync(Tag, FSignalBusPublishOptions::StaticStruct(), &Payload, FSignalBusPublishOptions(), 1.0);
			}
		},
		FSignalBusListenOptions(),
		0.0);

	TestNotEqual(TEXT("Depth-guard test listener handle is valid."), Handle, uint64(0));

	AddExpectedError(TEXT("SignalBus dispatch depth exceeded max depth"), EAutomationExpectedErrorFlags::Contains, 1);

	const FSignalBusPublishOptions Payload = MakePayload(41.0f);
	TestTrue(TEXT("Initial publish succeeds."), Runtime->PublishSync(Tag, FSignalBusPublishOptions::StaticStruct(), &Payload, FSignalBusPublishOptions(), 1.0));
	TestEqual(TEXT("Dispatch depth cap prevents unbounded recursion."), CallbackCount, 2);

	Runtime->UnregisterListener(Handle);
	Runtime->Shutdown();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSignalBusOwnerDestroyedSafetyTest,
	"SignalBus.Lifecycle.OwnerDestroyed.SafeNoCallbackBody",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSignalBusOwnerDestroyedSafetyTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	const FGameplayTag Tag = RequireTag(*this, TEXT("SignalBus.Test.Lifecycle"));
	if (!Tag.IsValid())
	{
		return false;
	}

	const TSharedRef<FSignalBusRuntime, ESPMode::ThreadSafe> Runtime = MakeShared<FSignalBusRuntime, ESPMode::ThreadSafe>(TWeakObjectPtr<UWorld>(), FSignalBusRuntimeConfig());

	UWorld* OwnerObject = NewObject<UWorld>(GetTransientPackage(), NAME_None, RF_Transient);
	TWeakObjectPtr<UObject> WeakOwner(OwnerObject);
	TestTrue(TEXT("Owner object starts valid."), WeakOwner.IsValid());

	int32 OwnerBoundCalls = 0;
	const uint64 Handle = Runtime->RegisterListener(
		Tag,
		FSignalBusPublishOptions::StaticStruct(),
		[WeakOwner, &OwnerBoundCalls](const FGameplayTag ActualTopic, const UScriptStruct* StructType, const void* PayloadBytes)
		{
			(void)ActualTopic;
			(void)StructType;
			(void)PayloadBytes;
			if (WeakOwner.IsValid())
			{
				++OwnerBoundCalls;
			}
		},
		FSignalBusListenOptions(),
		0.0);
	TestNotEqual(TEXT("Owner-bound listener handle is valid."), Handle, uint64(0));

	const FSignalBusPublishOptions Payload = MakePayload(51.0f);
	TestTrue(TEXT("Publish with valid owner succeeds."), Runtime->PublishSync(Tag, FSignalBusPublishOptions::StaticStruct(), &Payload, FSignalBusPublishOptions(), 1.0));
	TestEqual(TEXT("Owner-bound callback body runs while owner is valid."), OwnerBoundCalls, 1);

	OwnerObject->MarkAsGarbage();
	CollectGarbage(RF_NoFlags);
	TestFalse(TEXT("Owner object becomes invalid after GC."), WeakOwner.IsValid());

	TestTrue(TEXT("Publish after owner destruction still succeeds safely."), Runtime->PublishSync(Tag, FSignalBusPublishOptions::StaticStruct(), &Payload, FSignalBusPublishOptions(), 2.0));
	TestEqual(TEXT("Owner-bound callback body is skipped after owner destruction."), OwnerBoundCalls, 1);

	Runtime->UnregisterListener(Handle);
	Runtime->Shutdown();
	return true;
}

#endif
