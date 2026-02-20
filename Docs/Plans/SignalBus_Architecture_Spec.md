# SignalBus Plugin Architecture Spec (UE 5.7)

## Summary
SignalBus is a world-scoped hybrid messaging layer for Unreal Engine that combines:
1. A synchronous gameplay lane for deterministic same-frame coordination on the game thread.
2. An asynchronous ingest-and-flush lane for cross-thread producers and deferred gameplay-safe delivery.

Routing uses `FGameplayTag` topic hierarchies. Payloads are `UScriptStruct`-backed value types. Listener ownership is explicit and weakly bound for `UObject` safety. The system is designed as a core infrastructure plugin for large modular projects (multiple modules + Game Features + DLC) without replacing replication, GAS events, or delegates.

Delivery contract summary:
1. World-scoped routing per `UWorld`.
2. Game-thread delivery by default.
3. Explicit async ingestion with per-topic FIFO ordering in async lane only.
4. No guaranteed ordering across different topics or between sync and async lanes.
5. At-most-once delivery with no implicit retries.
6. Optional sticky latest-per-topic state.
7. No replication semantics.

## 1. Architectural Motivation
UE projects need hybrid messaging because runtime work is split between:
1. Deterministic game-thread gameplay flows (ability activation, actor state transitions, UI state fan-out).
2. Background producers (async loading, telemetry ingestion, AI preprocessing, online callbacks) that must hand off safely to gameplay.

Where delegates break down:
1. Delegates are point-to-point and ownership-coupled; they are hard to evolve across modules/plugins.
2. Delegate signatures become compile-time coupling points, causing churn during long project lifecycles.
3. Cross-module discoverability and debugging is poor compared to topic-routed systems.

Where GAS gameplay events are too specialized:
1. GAS gameplay events are excellent within ability workflows, but are not general-purpose cross-system infrastructure.
2. Non-GAS systems (frontend flow, world partition events, economy systems) still need loose coupling.
3. GAS event transport semantics should remain domain-specific, not become global project bus semantics.

Why tag-routed messaging helps modularity:
1. `FGameplayTag` hierarchy naturally supports domain scoping (`SignalBus.Combat.Damage`, `SignalBus.Inventory.Changed`).
2. Parent subscription allows coarse listeners for analytics/debug tooling without tight type dependencies.
3. Modules and Game Features can subscribe/publish by contract without compile-time awareness of publishers.

Threading/modularity pressure examples:
1. Async asset stream completion emits to gameplay consumers next frame.
2. Dedicated subsystem plugin publishes state changes consumed by optional Game Features that may activate late.
3. Worker-thread simulation outputs snapshot events consumed safely on game thread.

## 2. Design Principles
1. World-scoped ownership: one bus instance per `UWorld`, no global singleton gameplay state.
2. Deterministic gameplay safety: sync lane is game-thread only; async lane flushes at controlled sync points.
3. Async safety boundaries: worker threads may enqueue only value payloads; UObject mutation happens on game thread.
4. Minimal payload coupling: payloads are stable `USTRUCT` contracts, not heavyweight object graphs.
5. Debuggability first: every publish path supports trace + log + stats hooks.
6. Performance-aware design: low allocation pressure, bounded queues, predictable flush costs.
7. Modular contract clarity: topic namespace ownership and payload versioning are explicit.
8. Non-overreach: SignalBus does not replace replication, RPC, GAS events, or normal delegates where direct coupling is preferred.

## 3. High-Level Architecture
### Core components
1. `USignalBusWorldSubsystem : UWorldSubsystem`
2. `FSignalBusRuntime` (non-UObject core state, thread-safe internals)
3. `FSignalBusListenerHandle` (opaque registration token)
4. `FSignalBusTopicRegistry` (optional validation/metadata)
5. `FSignalBusStickyStore` (retained latest-per-topic payloads with TTL)
6. `FSignalBusTrace`/`FSignalBusStats` helpers

### Lanes
1. Sync dispatch lane:
   - `PublishSync` on game thread.
   - Immediate dispatch to matching listeners.
   - Parent-topic bubbling supported.
2. Async queue lane:
   - `EnqueueAsync` from any thread.
   - MPSC ingress queues keyed by flush lane.
   - Flush on game thread at configured tick phase, then dispatch via same listener routing logic.

### Topic routing model
1. Topic key: `FGameplayTag`.
2. Listener match:
   - `Exact` topic match.
   - `Partial` parent match (topic hierarchy walk).
3. Routing structure:
   - Primary map keyed by exact topic.
   - Publish walk from leaf to direct parents.

### Listener lifecycle
1. Register returns handle.
2. Unregister explicit or automatic on invalid weak owner.
3. Deferred mutation during dispatch: add/remove requests queued and applied before/after batch.
4. World teardown triggers full listener invalidation.

### Payload typing model
1. Publish API takes `UScriptStruct*` + payload bytes via templated wrappers.
2. Listener declares expected struct type.
3. Runtime validates type compatibility (`SentStruct->IsChildOf(ExpectedStruct)` style policy).
4. Mismatch logs error and skips callback.

### Textual diagram
1. Producer (GT or worker) -> SignalBus API
2. If Sync + GT -> Routing map -> Listener callbacks
3. If Async -> MPSC queue -> Tick flush -> Routing map -> Listener callbacks
4. Optional sticky write/read path wraps publish/subscribe

## 4. Threading Model
1. Game thread guarantees:
   - All default listener callbacks execute on game thread.
   - Sync publish allowed only on game thread and dispatches immediately in the same frame.
2. Async producer rules:
   - Any thread may call `EnqueueAsync`.
   - World context must be captured on enqueue so messages route to the correct world instance.
   - Payload is copied to owned queue storage on enqueue.
   - Delivery is at-most-once with no implicit retry behavior.
   - No raw UObject lifetime assumptions in worker path.
   - If captured world context is invalid at flush time, message is dropped, warning is logged, and drop metrics are incremented.
3. Tick-based flushing:
   - `USignalBusWorldSubsystem::Tick` (or tick function chain) flushes queued async messages.
   - Default flush phase: `TG_PostPhysics`.
   - Configurable flush placement supports pre-physics, post-update, or custom tick-function integration.
   - Optional budget controls: max messages/frame and time-slice cap.
4. UObject safety:
   - Listener binding helpers accept `TWeakObjectPtr`.
   - Invalid owners auto-unbind.
   - Async producer APIs reject/guard payload patterns that imply unsafe UObject dereference.
5. Cross-world isolation:
   - Separate bus per `UWorld`.
   - No cross-world routing by default.
   - PIE and multiplayer worlds remain isolated.

## 5. Message Lifecycle
1. Publishing sync:
   - Caller invokes `PublishSync(Topic, Payload)`.
   - Validate topic + payload type.
   - Dispatch to exact + parent listeners immediately.
2. Publishing async:
   - Caller invokes `EnqueueAsync(Topic, Payload, Meta)`.
   - Payload copied into queue node.
   - Return enqueue result and drop reason if failed.
3. Queueing and flushing:
   - MPSC enqueue.
   - On flush, dequeue batch, apply ordering per topic (FIFO), dispatch.
   - No cross-topic ordering guarantee.
   - No guaranteed relative ordering between async and sync publishes.
4. Listener registration:
   - Register with topic, match mode, expected struct, callback, options.
   - Returns handle.
5. Listener unregistration:
   - Explicit handle removal or deferred removal on invalid callback owner.
6. Late subscribers:
   - Optional immediate replay from sticky store.
7. Sticky messages:
   - Opt-in per topic config.
   - Store latest payload only per topic.
   - TTL and memory cap eviction policies.
   - TTL is measured against `UWorld` time, not wall clock.
   - Expiration is based on publish timestamp relative to world time.
   - Replay on registration when `bReplayStickyOnBind` is set.
   - Replay does not refresh TTL.
8. Reentrancy behavior:
   - Nested publishes from listeners are allowed.
   - Listener add/remove operations are deferred during dispatch.
   - Dispatch depth safeguards are required to prevent runaway recursion.
9. Delivery semantics:
   - At-most-once delivery.
   - No implicit retries.

## 6. Payload Design Guidelines
1. Prefer struct-only payloads (`USTRUCT(BlueprintType)` for BP-facing contracts).
2. Avoid owning UObject pointers in payloads.
3. If object identity is required, use `TWeakObjectPtr` or stable IDs and resolve on consume.
4. Enforcement for async payload safety:
   - Async payloads must be value types or weak references.
   - Raw UObject ownership in async payloads is prohibited.
   - Development builds should include validation hooks and asserts.
   - Optional static analysis or payload traits can enforce team-wide compliance.
5. Versioning:
   - Never mutate payload struct semantics silently.
   - Add fields with backward-compatible defaults.
   - For breaking changes, create new payload type and optionally new topic version suffix.
6. Serialization:
   - Async queue uses in-memory copy, not network serialization.
   - For save/replay integration, add adapter serializers outside core bus.
7. Memory ownership:
   - Queue owns payload copy until dispatch completes.
   - Listener must not store raw payload pointers past callback.

## 7. Topic Namespace Strategy
1. Root prefix: `SignalBus`.
2. Domain hierarchy examples:
   - `SignalBus.Combat.*`
   - `SignalBus.Inventory.*`
   - `SignalBus.UI.*`
   - `SignalBus.System.*`
3. Ownership:
   - Each top-level subtree owned by one module/plugin team.
4. Anti-proliferation policy:
   - Require topic registration entry for new top-level or high-volume topics.
   - Prefer stable semantic topics over per-asset/per-instance tags.
   - Limit hierarchy depth where practical.
   - Warn on overly broad subscriptions.
   - Provide tooling/reporting to detect high-fanout topics.
5. Documentation:
   - Maintain a generated or curated topic catalog with owner, payload type, retention policy, and intended consumers.

## 8. Performance Characteristics
1. Sync lane:
   - Similar order of magnitude to dynamic dispatch maps; generally slower than direct delegate call but far more decoupled.
   - Cost drivers: hierarchy walk, listener array iteration, type checks.
2. Async lane:
   - Overhead from payload copying and queue contention.
   - Predictable if payloads remain small/value-oriented.
   - Requires explicit backpressure policy to prevent unbounded growth.
3. Memory churn:
   - Use pooled queue nodes or reserve strategy.
   - Avoid large transient payload allocations.
4. Queue capacity and drop policy:
   - Use a global queue cap with per-topic sub-caps by default.
   - Define deterministic drop behavior (oldest/newest and optional priority-aware variants).
   - Emit telemetry whenever drops occur.
   - Include starvation-avoidance logic in flush policy.
5. Expected usage:
   - High-frequency micro-events should stay local with direct delegates.
   - SignalBus is best for cross-system state/event contracts.

## 9. Networking Strategy
1. SignalBus does not replicate messages directly.
2. Use adapters:
   - Server-side publish -> replication/RPC adapter -> client-side publish mirror.
   - Client-side intent -> RPC -> server authoritative publish.
3. Keep authoritative game state in replication/GAS systems.
4. Mirror only meaningful contract-level events; do not mirror every internal message.

## 10. Game Feature / Modular Integration
1. Activation lifecycle:
   - Feature registers listeners during activation.
   - Feature unregisters on deactivation.
2. Event loss prevention:
   - Critical state uses sticky topics (latest snapshot) instead of transient-only events.
3. Sticky replay on activation:
   - Late-activated features can request immediate replay for configured topics.
4. Runtime modularity:
   - No hard dependency on feature module classes in core bus.
   - Contracts are topic + payload type only.
5. Deactivation safety:
   - Weak-owner callbacks auto-drop if object graph unloads.
   - Handle invalidation on world teardown avoids dangling cross-plugin callbacks.

## 11. Debugging and Observability
1. Logging:
   - `LogSignalBus` with `Verbose` for publish, `VeryVerbose` for dispatch detail, `Warning/Error` for contract violations.
2. Tracing:
   - `TRACE_CPUPROFILER_EVENT_SCOPE` around enqueue/flush/dispatch.
   - Optional Unreal Insights events per topic for volume and latency.
3. Runtime inspection:
   - Console command set:
     - `SignalBus.DumpListeners`
     - `SignalBus.DumpTopicStats`
     - `SignalBus.DumpQueue`
4. Metrics:
   - Queue depth per world.
   - Messages enqueued/dropped/dispatched per frame.
   - Average flush time and max spike.
   - Sticky store memory usage and eviction count.

## 12. Failure Modes and Pitfalls
1. Ordering assumptions:
   - No global order across topics.
   - No guaranteed ordering between sync and async lanes.
   - Mitigation: document per-topic FIFO in async lane only.
2. Reentrancy:
   - Listener publishes while dispatching can mutate routing unexpectedly.
   - Mitigation: deferred registration/unregistration, clear nested publish semantics, and dispatch depth safeguards.
3. Async UObject hazards:
   - Worker thread captures raw UObject pointers.
   - Mitigation: value payloads + weak owner checks + GT-only default callbacks + dev-build validation asserts.
4. ABI/plugin breakage:
   - Payload struct changes across DLC/plugin boundaries.
   - Mitigation: strict versioning rules and compatibility tests.
5. Queue growth:
   - Producer rate exceeds flush budget.
   - Mitigation: global cap + per-topic sub-caps, deterministic drop policy, drop telemetry, starvation-avoidance controls.
6. Shutdown races:
   - Publish during world teardown.
   - Mitigation: `bIsShuttingDown` guard and deterministic teardown order.
7. Invalid world routing:
   - Async message queued for world that is gone by flush time.
   - Mitigation: drop with warning and metric increment; never reroute across worlds.

## 13. Suggested Implementation Roadmap
### Phase 1: MVP core
1. `USignalBusWorldSubsystem`
2. Sync publish/listen with `FGameplayTag` routing and exact/partial match
3. Type-checked `USTRUCT` payload dispatch
4. Listener handles + weak UObject helper binding
5. Basic logs + minimal stats

### Phase 2: Async ingest
1. Thread-safe MPSC queue
2. GT tick flush lane
3. Per-topic FIFO guarantee
4. Queue cap + drop telemetry
5. Basic Unreal Insights instrumentation

### Phase 3: Sticky + modular support
1. Sticky store (latest-per-topic)
2. TTL + memory cap eviction
3. Replay-on-bind option for Game Features
4. Topic catalog tooling and ownership metadata

### Phase 4: Hardening
1. Advanced diagnostics commands
2. Stress/perf test suite
3. Compatibility tests for plugin/DLC payload versions
4. Optional worker-thread listener lane for data-only consumers
5. Structured Unreal Insights tracing integration

### Post-MVP Enhancements
1. Runtime signal introspection tooling.
2. Automated topic contract documentation.
3. Expanded worker-thread listener capabilities under explicit safety gates.

## Public APIs / Interfaces / Types (proposed)
1. `USignalBusWorldSubsystem : UWorldSubsystem`
2. `FSignalBusListenerHandle`
3. `enum class ESignalBusMatchType : uint8 { Exact, Partial }`
4. `struct FSignalBusPublishOptions` (lane, sticky write, drop policy override)
5. `struct FSignalBusListenOptions` (match type, replay sticky, thread/lane preference)
6. `template<typename TPayload> FSignalBusListenerHandle RegisterListener(FGameplayTag Topic, ...)`
7. `template<typename TPayload> void PublishSync(FGameplayTag Topic, const TPayload& Payload)`
8. `template<typename TPayload> bool EnqueueAsync(FGameplayTag Topic, const TPayload& Payload, const FSignalBusPublishOptions& Options)`
9. `void Unregister(FSignalBusListenerHandle Handle)`

## Test Cases and Scenarios
1. Sync exact match dispatch on GT.
2. Parent-topic partial match receives child topic publish.
3. Type mismatch logs error and does not invoke callback.
4. Async enqueue from worker thread, flush on GT, callback order FIFO per topic.
5. Listener owner UObject GC/deletion causes safe auto-unbind.
6. Reentrant publish during callback does not corrupt listener map.
7. Sticky replay returns latest payload to late subscriber.
8. Sticky TTL eviction removes expired payload.
9. Game Feature activation receives sticky state; deactivation unregisters cleanly.
10. Multi-world isolation: no cross-world leakage in PIE.
11. Queue cap behavior: drops counted and surfaced in metrics.
12. World teardown: no callback after shutdown, no crashes.

## Assumptions and Defaults Chosen
1. Ordering: per-topic FIFO within a world/lane.
2. Delivery scope: game-thread callback default, explicit opt-in worker callbacks for non-UObject-safe consumers.
3. Sticky retention: latest-per-topic with optional TTL and memory cap.
4. World scope: one bus instance per `UWorld`.
5. SignalBus is non-replicating by design; networking uses adapters.
6. Async delivery semantics: at-most-once with no implicit retries.
7. Cross-lane ordering is intentionally undefined between sync and async publishes.
8. Sticky TTL is evaluated in `UWorld` time and replay does not refresh TTL.
9. Invalid-world async fallback defaults to drop + warning + metrics (no cross-world reroute).
