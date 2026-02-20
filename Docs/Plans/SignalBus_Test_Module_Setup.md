# SignalBus Plugin Testing Module Setup Guide

This document describes the recommended Unreal Engine project structure
and configuration for using a **separate developer test module** for the
SignalBus plugin.\
This approach mirrors Epic's own patterns (e.g.,
`AsyncMessageSystemTests`) and keeps runtime code clean while enabling
robust automated testing.

------------------------------------------------------------------------

## Overview

The SignalBus plugin consists of:

-   **Runtime module:** `SignalBus`
-   **Developer test module:** `SignalBusTests`

The test module:

-   Contains automation tests only
-   Is excluded from shipping builds
-   Depends on the runtime module
-   Allows heavy testing without runtime pollution

This structure is recommended for infrastructure plugins.

------------------------------------------------------------------------

## Recommended Plugin Folder Layout

Your runtime module already lives at:

    Plugins/SignalBus/Source/SignalBus/

Add a sibling module:

    Plugins/SignalBus/
    ├─ SignalBus.uplugin
    └─ Source/
       ├─ SignalBus/
       │  ├─ Public/
       │  └─ Private/
       │
       └─ SignalBusTests/
          ├─ Public/        (usually empty)
          └─ Private/
             ├─ SignalBusRoutingTests.cpp
             ├─ SignalBusAsyncTests.cpp
             └─ SignalBusStickyTests.cpp

This mirrors Epic's internal plugin structure.

------------------------------------------------------------------------

## SignalBusTests.Build.cs Template

Create:

    Plugins/SignalBus/Source/SignalBusTests/SignalBusTests.Build.cs

Use this baseline:

``` csharp
using UnrealBuildTool;

public class SignalBusTests : ModuleRules
{
    public SignalBusTests(ReadOnlyTargetRules Target) : base(Target)
    {
        Type = ModuleType.Developer;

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
```

### Why Developer module?

-   Excluded from shipping builds
-   Editor/dev only
-   Prevents runtime dependency leakage

------------------------------------------------------------------------

## Update the Plugin Descriptor (.uplugin)

Add the developer test module:

``` json
{
  "Modules": [
    {
      "Name": "SignalBus",
      "Type": "Runtime"
    },
    {
      "Name": "SignalBusTests",
      "Type": "Developer"
    }
  ]
}
```

Unreal will automatically:

-   Include tests in editor builds
-   Exclude them from packaged runtime builds

------------------------------------------------------------------------

## Example First Automation Test

Create:

    Source/SignalBusTests/Private/SignalBusSanityTest.cpp

Example:

``` cpp
#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
    FSignalBusSanityTest,
    "SignalBus.Basic.Sanity",
    EAutomationTestFlags::EditorContext |
    EAutomationTestFlags::EngineFilter
)

bool FSignalBusSanityTest::RunTest(const FString&)
{
    TestTrue(TEXT("SignalBus sanity check"), true);
    return true;
}

#endif
```

------------------------------------------------------------------------

## Running Tests

From the Unreal Editor:

    Window → Developer Tools → Session Frontend → Automation

Or command line (useful for CI):

    UEEditor-Cmd.exe Project.uproject -ExecCmds="Automation RunTests SignalBus"

------------------------------------------------------------------------

## Best Practices for SignalBus Tests

### 1. Keep runtime clean

The runtime module should never depend on the test module.

Dependency direction:

    SignalBusTests → SignalBus

Never the reverse.

------------------------------------------------------------------------

### 2. Avoid exposing public test APIs

Keep:

    SignalBusTests/Public/

empty unless absolutely necessary.

This prevents accidental runtime usage.

------------------------------------------------------------------------

### 3. Always gate tests

Wrap automation tests with:

``` cpp
#if WITH_DEV_AUTOMATION_TESTS
```

Prevents unintended inclusion.

------------------------------------------------------------------------

### 4. Focus early tests on core guarantees

Recommended first tests:

-   Sync routing correctness
-   Async queue flushing
-   Sticky message replay
-   UObject lifetime safety
-   World teardown behavior

These areas are the most error-prone.

------------------------------------------------------------------------

## Recommended Test Categories

Establish categories early:

    SignalBus.Sync.*
    SignalBus.Async.*
    SignalBus.Sticky.*
    SignalBus.WorldLifecycle.*
    SignalBus.Stress.*

Benefits:

-   Easier CI filtering
-   Clear test organization
-   Future scalability

------------------------------------------------------------------------

## Long-Term Benefits of This Structure

-   Cleaner runtime plugin packaging
-   Better async stress testing capability
-   Easier CI automation
-   Alignment with Epic plugin practices
-   Future Marketplace or open-source readiness

------------------------------------------------------------------------

## Final Recommendation

For an infrastructure plugin like SignalBus:

-   Use a dedicated developer test module (`SignalBusTests`)
-   Keep runtime module isolated
-   Add automation tests early
-   Maintain strict dependency direction

This approach scales best over the lifetime of a serious Unreal Engine
plugin.
