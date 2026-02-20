// Copyright Epic Games, Inc. All Rights Reserved.

using UnrealBuildTool;

public class SignalBusTests : ModuleRules
{
	public SignalBusTests(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;

		PrivateDependencyModuleNames.AddRange(new[]
		{
			"Core",
			"CoreUObject",
			"Engine",
			"SignalBus",
			"GameplayTags"
		});

		if (Target.bBuildEditor)
		{
			PrivateDependencyModuleNames.Add("UnrealEd");
		}
	}
}
