// Copyright Epic Games, Inc. All Rights Reserved.

#include "SignalBus/SignalBusWorldSubsystem.h"

#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "HAL/IConsoleManager.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(SignalBusWorldSubsystem)

static FAutoConsoleCommand GSignalBusDumpListenersCmd(
	TEXT("SignalBus.DumpListeners"),
	TEXT("Dump SignalBus listener counts for all active worlds."),
	FConsoleCommandDelegate::CreateStatic(&USignalBusWorldSubsystem::DumpListenersForAllWorlds));

static FAutoConsoleCommand GSignalBusDumpQueueCmd(
	TEXT("SignalBus.DumpQueue"),
	TEXT("Dump SignalBus async queue stats for all active worlds."),
	FConsoleCommandDelegate::CreateStatic(&USignalBusWorldSubsystem::DumpQueuesForAllWorlds));

static FAutoConsoleCommand GSignalBusDumpTopicStatsCmd(
	TEXT("SignalBus.DumpTopicStats"),
	TEXT("Dump SignalBus per-topic publish/dispatch/drop stats for all active worlds."),
	FConsoleCommandDelegate::CreateStatic(&USignalBusWorldSubsystem::DumpTopicStatsForAllWorlds));

USignalBusWorldSubsystem& USignalBusWorldSubsystem::Get(const UObject* WorldContextObject)
{
	UWorld* World = GEngine->GetWorldFromContextObject(WorldContextObject, EGetWorldErrorMode::Assert);
	check(World);
	USignalBusWorldSubsystem* Subsystem = World->GetSubsystem<USignalBusWorldSubsystem>();
	check(Subsystem);
	return *Subsystem;
}

bool USignalBusWorldSubsystem::HasInstance(const UObject* WorldContextObject)
{
	UWorld* World = GEngine->GetWorldFromContextObject(WorldContextObject, EGetWorldErrorMode::ReturnNull);
	return World != nullptr && World->GetSubsystem<USignalBusWorldSubsystem>() != nullptr;
}

TSharedPtr<FSignalBusRuntime, ESPMode::ThreadSafe> USignalBusWorldSubsystem::GetSharedRuntime(const UObject* WorldContextObject)
{
	UWorld* World = GEngine->GetWorldFromContextObject(WorldContextObject, EGetWorldErrorMode::ReturnNull);
	if (World == nullptr)
	{
		return nullptr;
	}

	if (USignalBusWorldSubsystem* Subsystem = World->GetSubsystem<USignalBusWorldSubsystem>())
	{
		return Subsystem->Runtime;
	}

	return nullptr;
}

void USignalBusWorldSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);

	FSignalBusRuntimeConfig RuntimeConfig;
	RuntimeConfig.AsyncGlobalQueueCap = AsyncGlobalQueueCap;
	RuntimeConfig.AsyncPerTopicQueueCap = AsyncPerTopicQueueCap;
	RuntimeConfig.MaxAsyncMessagesPerFlush = MaxAsyncMessagesPerFlush;
	RuntimeConfig.MaxAsyncFlushTimeMs = MaxAsyncFlushTimeMs;
	RuntimeConfig.MaxDispatchDepth = MaxDispatchDepth;
	RuntimeConfig.DefaultDropPolicy = DefaultDropPolicy;

	Runtime = MakeShared<FSignalBusRuntime, ESPMode::ThreadSafe>(MakeWeakObjectPtr(GetWorld()), RuntimeConfig);
}

void USignalBusWorldSubsystem::Deinitialize()
{
	if (Runtime.IsValid())
	{
		Runtime->Shutdown();
		Runtime.Reset();
	}

	Super::Deinitialize();
}

void USignalBusWorldSubsystem::Tick(float DeltaTime)
{
	Super::Tick(DeltaTime);

	if (!Runtime.IsValid())
	{
		return;
	}

	Runtime->FlushAsync(GetWorldRef().GetTimeSeconds());
}

TStatId USignalBusWorldSubsystem::GetStatId() const
{
	RETURN_QUICK_DECLARE_CYCLE_STAT(USignalBusWorldSubsystem, STATGROUP_Tickables);
}

void USignalBusWorldSubsystem::UnregisterListener(const FSignalBusListenerHandle& Handle)
{
	check(IsInGameThread());

	if (!Handle.IsValid() || !Runtime.IsValid())
	{
		return;
	}

	if (Handle.Subsystem.Get() != this)
	{
		UE_LOG(LogSignalBus, Warning, TEXT("Attempted to unregister a listener handle owned by a different SignalBus subsystem."));
		return;
	}

	Runtime->UnregisterListener(Handle.HandleId);
}

void USignalBusWorldSubsystem::DumpListeners() const
{
	if (Runtime.IsValid())
	{
		Runtime->DumpListeners();
	}
}

void USignalBusWorldSubsystem::DumpQueue() const
{
	if (Runtime.IsValid())
	{
		Runtime->DumpQueue();
	}
}

void USignalBusWorldSubsystem::DumpTopicStats() const
{
	if (Runtime.IsValid())
	{
		Runtime->DumpTopicStats();
	}
}

void USignalBusWorldSubsystem::DumpListenersForAllWorlds()
{
	if (!GEngine)
	{
		return;
	}

	for (const FWorldContext& Context : GEngine->GetWorldContexts())
	{
		if (UWorld* World = Context.World())
		{
			if (USignalBusWorldSubsystem* Subsystem = World->GetSubsystem<USignalBusWorldSubsystem>())
			{
				UE_LOG(LogSignalBus, Display, TEXT("=== SignalBus listeners for world '%s' ==="), *GetNameSafe(World));
				Subsystem->DumpListeners();
			}
		}
	}
}

void USignalBusWorldSubsystem::DumpQueuesForAllWorlds()
{
	if (!GEngine)
	{
		return;
	}

	for (const FWorldContext& Context : GEngine->GetWorldContexts())
	{
		if (UWorld* World = Context.World())
		{
			if (USignalBusWorldSubsystem* Subsystem = World->GetSubsystem<USignalBusWorldSubsystem>())
			{
				UE_LOG(LogSignalBus, Display, TEXT("=== SignalBus queue for world '%s' ==="), *GetNameSafe(World));
				Subsystem->DumpQueue();
			}
		}
	}
}

void USignalBusWorldSubsystem::DumpTopicStatsForAllWorlds()
{
	if (!GEngine)
	{
		return;
	}

	for (const FWorldContext& Context : GEngine->GetWorldContexts())
	{
		if (UWorld* World = Context.World())
		{
			if (USignalBusWorldSubsystem* Subsystem = World->GetSubsystem<USignalBusWorldSubsystem>())
			{
				UE_LOG(LogSignalBus, Display, TEXT("=== SignalBus topic stats for world '%s' ==="), *GetNameSafe(World));
				Subsystem->DumpTopicStats();
			}
		}
	}
}

void FSignalBusListenerHandle::Unregister()
{
	if (USignalBusWorldSubsystem* StrongSubsystem = Cast<USignalBusWorldSubsystem>(Subsystem.Get()))
	{
		StrongSubsystem->UnregisterListener(*this);
	}

	Subsystem.Reset();
	Topic = FGameplayTag();
	HandleId = 0;
}
