# SignalBus Payload Struct Design Rules

*Unreal Engine Hybrid Messaging System*

This document defines **payload design standards** for structs used with
the SignalBus messaging layer.\
The goal is long‑term stability, cross‑module compatibility, async
safety, and predictable memory behavior.

These rules apply to all `USTRUCT` payloads used for:

-   Sync messaging
-   Async ingestion/flush delivery
-   Sticky/retained state topics
-   Game Feature plugin communication
-   Cross‑module contracts

------------------------------------------------------------------------

## 1. Core Design Principles

### 1. Value semantics first

Payloads should behave like data snapshots, not object graphs.

**Preferred:** - POD-style data - Immutable after publish - Copyable
without side effects

**Avoid:** - Stateful objects - Heavy UObject ownership - Hidden
external dependencies

------------------------------------------------------------------------

### 2. Stability over cleverness

Messaging payloads become long‑lived contracts.

Design for:

-   Backward compatibility
-   Cross-plugin longevity
-   Minimal churn

If uncertain --- simplify.

------------------------------------------------------------------------

### 3. Async safety is assumed

Even sync payloads may later move to async paths.

Design payloads so they:

-   Survive copying
-   Avoid thread affinity
-   Avoid implicit lifetime assumptions

------------------------------------------------------------------------

## 2. Required Structure Pattern

Example baseline:

``` cpp
USTRUCT(BlueprintType)
struct FInventoryChanged
{
    GENERATED_BODY()

    UPROPERTY()
    int32 ItemId = 0;

    UPROPERTY()
    int32 NewCount = 0;
};
```

### Required characteristics

-   `USTRUCT()` with reflection enabled
-   Default initialization for all fields
-   No required constructor parameters
-   No raw pointers unless weak/safe

------------------------------------------------------------------------

## 3. UObject Reference Rules

### Strong recommendation: avoid them

UObject pointers introduce:

-   GC lifetime hazards
-   Async thread violations
-   Cross-world instability

### If unavoidable

Use one of:

-   `TWeakObjectPtr<>`
-   `TSoftObjectPtr<>`
-   Stable IDs (preferred for async)

Always validate before use.

------------------------------------------------------------------------

## 4. Versioning Strategy

Never silently change payload meaning.

### Safe evolution

-   Add new fields with defaults
-   Preserve old semantics
-   Document behavioral changes

### Breaking changes

Create new payload type:

    FInventoryChanged_V2

Optionally version topic tag:

    SignalBus.Inventory.Changed.V2

Do NOT overload old structs.

------------------------------------------------------------------------

## 5. Memory & Performance Guidelines

### Keep payloads small

Recommended target:

-   \<128 bytes typical
-   \<512 bytes acceptable
-   Larger requires justification

Reasons:

-   Queue copying overhead
-   Cache friendliness
-   GC pressure reduction

------------------------------------------------------------------------

### Avoid heavyweight fields

Be cautious with:

-   Large `TArray`
-   `FString` blobs
-   Deep nested structs

Prefer IDs or summaries.

------------------------------------------------------------------------

## 6. Serialization Considerations

SignalBus itself does not replicate or persist payloads.

However payloads should still:

-   Serialize cleanly via UE reflection
-   Avoid transient-only assumptions
-   Avoid pointers that break serialization

Adapters may later persist or replicate them.

------------------------------------------------------------------------

## 7. Sticky Message Compatibility

Sticky payloads represent **current state**, not events.

Good sticky payloads:

-   Current game mode
-   Active UI context
-   Player profile snapshot
-   Feature activation state

Bad sticky payloads:

-   Damage events
-   Animation triggers
-   Transient telemetry

Design accordingly.

------------------------------------------------------------------------

## 8. Thread Safety Requirements

Payloads must:

-   Be copy-safe
-   Avoid mutable shared state
-   Avoid lazy initialization patterns

If worker listeners are enabled:

-   Treat payloads as immutable
-   Avoid UObject dereference

------------------------------------------------------------------------

## 9. Documentation Requirements

Each payload should document:

-   Intended topic(s)
-   Owning module
-   Version history
-   Sticky eligibility
-   Thread assumptions

A central payload catalog is recommended.

------------------------------------------------------------------------

## 10. Anti‑Patterns to Avoid

### ❌ Passing entire actors/components

Use IDs or minimal state snapshots.

### ❌ Embedding business logic

Payloads are data only.

### ❌ Implicit lifetime dependencies

Never assume referenced objects exist.

### ❌ Frequent schema churn

Messaging contracts should be stable.

------------------------------------------------------------------------

## 11. Recommended Naming Conventions

Payload structs:

    F[Domain][Action]
    FCombatDamageApplied
    FInventorySlotUpdated
    FUIContextChanged

Versioned payloads:

    FInventoryChanged_V2

Consistency improves tooling and debugging.

------------------------------------------------------------------------

## 12. Testing Expectations

Payloads should be tested for:

-   Copy/destruction correctness
-   Serialization compatibility
-   Async safety assumptions
-   Sticky replay correctness

Add automated compatibility tests for DLC/plugin boundaries.

------------------------------------------------------------------------

## Final Guidance

SignalBus payloads are **architectural contracts**.\
Treat them like public APIs:

-   Stable
-   Documented
-   Minimal
-   Thread-safe
-   Versioned deliberately

If a payload feels complicated, it probably shouldn't be a bus message.
