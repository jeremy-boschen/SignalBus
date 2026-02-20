// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "Misc/AutomationTest.h"
#include "SignalBus/SignalBusTypes.h"

namespace SignalBusTestHelpers
{
	inline FGameplayTag RequireTag(FAutomationTestBase& Test, const TCHAR* TagName)
	{
		const FGameplayTag Tag = FGameplayTag::RequestGameplayTag(FName(TagName), false);
		Test.TestTrue(FString::Printf(TEXT("Gameplay tag '%s' is registered."), TagName), Tag.IsValid());
		return Tag;
	}

	inline FSignalBusPublishOptions MakePayload(const float Marker, const bool bWriteSticky = false, const float StickyTTLSeconds = 0.0f)
	{
		FSignalBusPublishOptions Payload;
		Payload.bWriteSticky = bWriteSticky;
		Payload.StickyTTLSeconds = Marker;
		if (bWriteSticky && StickyTTLSeconds > 0.0f)
		{
			Payload.StickyTTLSeconds = StickyTTLSeconds;
		}
		return Payload;
	}

	inline FSignalBusPublishOptions MakePublishOptions(
		const bool bWriteSticky = false,
		const float StickyTTLSeconds = 0.0f,
		const ESignalBusDropPolicy DropPolicy = ESignalBusDropPolicy::DropNewest)
	{
		FSignalBusPublishOptions Options;
		Options.bWriteSticky = bWriteSticky;
		Options.StickyTTLSeconds = StickyTTLSeconds;
		Options.DropPolicy = DropPolicy;
		return Options;
	}

	inline float ReadMarker(const void* PayloadBytes)
	{
		return static_cast<const FSignalBusPublishOptions*>(PayloadBytes)->StickyTTLSeconds;
	}
}
