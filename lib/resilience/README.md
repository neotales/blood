# neotales.resilience (Blood)

Circuit breakers, bulkheads, rate limiters, timeouts, fallbacks, and a
pipeline that composes them around `neotales.retry`. Depends on
`neotales.retry` only. A Blood port of the `neotales-resilience` crate in
`~/work/rs/retry/resilience`, shaped for Blood values: it covers the same
core components (breaker, bulkhead, limiter, timeout, fallback, pipeline)
with a fixed composition order, and deliberately omits the Rust crate's
GCRA limiter, hedging, async execution, cancellation tokens, and
observer/event APIs — integrated state is
owned plain values driven with `mut` methods, and time is an injected
`now_ms: u64` (from `neotales.retry.ManualClock`, `std.sys.Clock.Test`, or
`neotales.retry.system_now_ms()`) rather than a stored clock trait object,
so tests advance time explicitly and never sleep.

## Install

This package lives at `lib/resilience` in the `neotales/blood` workspace:

```sh
blood pkg add github:neotales/blood --path lib/resilience
```

Examples below are from a consuming package, so names carry the
`neotales.resilience.` prefix.

## Examples

**Trip a breaker, reject fast, probe, heal.** Consecutive-mode trips after
`failure_threshold` failures in a row; its half-open probe is admitted only
after `open_ms`, one at a time by default.

```blood
pub fn breaker_flow() -> bool fails { neotales.resilience.BreakerError } {
    let b = neotales.resilience.CircuitBreaker.with_threshold(2u64, 1000u64)?
    let _one = b.execute_at(0u64, { () -> Result<str, str> => .Err("down") })
    let _two = b.execute_at(0u64, { () -> Result<str, str> => .Err("down") })
    // b.state_at(0u64) == BreakerState.Open — and try_acquire is .None
    match b.try_acquire(1000u64) {
        .Some(permit) => {
            b.record_success(1000u64, permit)
            b.state_at(1000u64) == neotales.resilience.BreakerState.Closed
        }
        .None => false,
    }
}
// breaker_flow()? == true
```

Or settle in one call with `execute_at(now, f) -> Option<Result<T, E>>`
(`.None` = rejected, `f` not called). Permits are move-only tokens: each is
consumed by exactly one settlement — `record_success`, `record_failure`,
or `ignore` (the neutral release for a call cancelled or rejected locally
before it ever ran downstream, so no probe slot leaks). A permit remembers
its generation, which bumps on every trip *and* every close: settling a
stale permit is ignored, so a slow completion cannot close a freshly
opened breaker, reopen a closed one, or erase the new epoch's failures.

**Trip on failure rate instead.** Retain the last `window_size` outcomes
and trip when failures reach `percent` of them (once `min_calls` are in):

```blood
let cfg = neotales.resilience.CircuitBreakerConfig.new(99u64, 500u64)
    .with_failure_rate(4u64, 4u64, 50u64)
let b = neotales.resilience.CircuitBreaker.new(cfg)?
// two failures in the first four outcomes trip the breaker
```

`validate()` reports `ZeroThreshold`, `ZeroWindowSize`,
`BadFailureRate { percent }`, `ZeroProbes`, and
`MinCallsExceedsWindow { min_calls, window_size }` (a minimum above the
window could never trip). Manual control:
`trip(mut b, now_ms)` opens for a full cooldown; `reset(mut b)` closes and
invalidates outstanding permits. `with_half_open_probes(n)` admits `n`
concurrent probes.

**Bound concurrency with a FIFO bulkhead.** `try_acquire` never barges past
a queue; `enqueue` + `poll_queue` promote strictly in order, and `cancel`
retires a queued ticket whose caller gave up (so an abandoned front ticket
cannot wedge the queue). The guard-style alternative is `with_permit`,
which acquires and releases around your call so a slot cannot leak.

```blood
pub fn bulkhead_flow() -> bool {
    let b = neotales.resilience.Bulkhead.new(1u64, 2u64)
    let held = b.try_acquire()
    let ticket = b.enqueue()
    match held {
        .Some(permit) => b.release(permit),
        .None => false,
    }
    match ticket {
        // The slot is free and this ticket is at the queue front.
        .Some(place) => match b.poll_queue(place) {
            .Some(slot) => b.release(slot),
            .None => false,
        },
        .None => false,
    }
}
```

**Rate limit with a token bucket.** Burst `capacity` (clamped to
`u64::MAX / 1000` so milli-token accounting cannot overflow), refill
`refill_per_second`; `retry_after_ms` says when the next token lands and
never traps, whatever the deficit or rate. A backward clock reading mints
nothing and never rewinds the refill stamp.
`RateLimiter.fixed_window(limit, window_ms)` is the windowed alternative
(next window starts at the first call after it elapses).

```blood
pub fn bucket_flow() -> bool {
    let bucket = neotales.resilience.TokenBucket.new(3u64, 2u64)
    let _spent = bucket.try_acquire_n(0u64, 3u64)
    !bucket.try_acquire(0u64) && bucket.retry_after_ms(0u64, 1u64) == 500u64
}
// bucket_flow() == true   (capacity 3 emptied; at 2 tokens/sec one lands in 500 ms)
```

**Compose everything in a pipeline.** Fixed order: rate limiter →
bulkhead slot (held across retries) → breaker admission → retry loop
(decision, elapsed budget, retry budget, timeout) → fallback value. The
breaker settles once with the final outcome; a fallback masks the error
for the caller but still records a breaker failure.

```blood
pub fn composed() -> neotales.resilience.Outcome<str, str> fails { neotales.retry.PolicyError, neotales.resilience.BreakerError } {
    let retry = neotales.retry.RetryPolicy.new(3u64, neotales.retry.Backoff.fixed(5u64))?
    let pipe = neotales.resilience.Pipeline.new()
        .with_retry(retry)
        .with_breaker(move neotales.resilience.CircuitBreaker.with_threshold(2u64, 1000u64)?)
        .with_timeout_ms(120u64)
    pipe.execute_recorded_with_fallback(move "cached", { (_e: str, _a: u64, _d: u64) -> neotales.retry.RetryDecision => neotales.retry.RetryDecision.Retry }, { () -> Result<str, str> => .Err("down") })
}
// composed() == Outcome.Fallback { value: "cached", attempts: 3u64 }
```

**Cross-call state needs a real injected clock.** `execute_recorded*` runs
a virtual clock that starts at `0` per execution (jitter seeded with
`neotales.retry.RECORDED_SEED`) — perfect for retry and timeout logic in
one call, but breaker cooldowns and limiter refills across calls need
`execute` with `now_ms`/`sleep_ms_fn` closures over `std.sys.Clock.Test`
(the sleeper advances the test clock), `execute_with_rng` when you want a
deterministic jitter generator on that path, or `execute_simple` against
the system clock. Timeouts are cooperative: checked before attempts,
before scheduling waits (after `decide` returns, so a slow decision is
charged), and when a call returns, so an overrunning call is reported
`TimedOut` when it returns — never `Success`/`Failure` — and never
mid-flight. A zero timeout expires before admission: no limiter token,
bulkhead slot, or breaker permit is spent and the operation is not called.
Every wait is clamped to the retry policy's per-wait cap
(`with_max_retry_after_ms`/`with_max_wait_ms`, else
`neotales.retry.MAX_WAIT_MS`), including server `Retry-After` minimums.

> **Warning:** `execute_simple` retries *every* error with no idempotency
> check. Only use it for idempotent operations — replaying a POST, charge,
> or email after a timeout can duplicate its effects. Use
> `execute_simple_decided` (or `execute`) and return
> `RetryDecision.Abort` for non-retryable errors.

Standalone one-shot helpers: `run_with_timeout(timeout, now_ms, f)` and
`run_with_fallback(move fallback, f) -> T` (the fallback on failure, the
value on success), plus the `TimeoutPolicy` / `FallbackPolicy<T>` values.

## API overview

### Circuit breaker (`CircuitBreaker`, `CircuitBreakerConfig`, `BreakerPermit`)

- `CircuitBreakerConfig.new(failure_threshold, open_ms)` (consecutive
  mode), `.with_failure_rate(window_size, min_calls, percent)`,
  `.with_half_open_probes(n)`; `validate() -> Option<BreakerError>`.
- `CircuitBreaker.new(config) fails { BreakerError }`,
  `with_threshold(threshold, open_ms)`.
- `try_acquire(mut b, now_ms) -> Option<BreakerPermit>`,
  `record_success(record_failure)(mut b, now_ms, move permit)` and
  `ignore(mut b, move permit) -> bool` (each consumes the move-only
  permit; `ignore` neutrally releases a probe slot),
  `execute_at(mut b, now_ms, f) -> Option<Result<T, E>>`.
- Reads: `state_at(b, now_ms)` (`Closed`/`Open`/`HalfOpen`),
  `state(b)` (stored phase), `config()`, `consecutive_failures()`,
  `probes_in_flight()`, `window_calls()`. Manual: `trip(mut b, now_ms)`,
  `reset(mut b)`.

### Bulkhead (`Bulkhead`, `BulkheadPermit`, `BulkheadTicket`)

- `Bulkhead.new(max_concurrent, max_queued)`.
- `try_acquire(mut b) -> Option<BulkheadPermit>` (no barging past a queue),
  `enqueue(mut b) -> Option<BulkheadTicket>`,
  `poll_queue(mut b, ticket) -> Option<BulkheadPermit>` (front only),
  `cancel(mut b, move ticket) -> bool` (retires a queued place; `false`
  when unknown or already promoted),
  `release(mut b, move permit) -> bool` (consumes the permit; an unknown
  id is a no-op `false`),
  `is_queued(b, ticket)`. Permits and tickets are move-only per-instance
  ids: never transplant them between bulkheads.
- Guard form: `with_permit(mut b, f) -> Option<Result<T, E>>`.
- Reads: `in_flight()`, `queued()`, `available_slots()`, `max_concurrent()`,
  `max_queued()`. Zero concurrency + zero queue rejects immediately.

### Rate limiting (`TokenBucket`, `RateLimiter`)

- `TokenBucket.new(capacity, refill_per_second)` — starts full; tokens in
  milli-tokens internally; capacity clamped to `u64::MAX / 1000`; not
  `Copy` (passing it by value cannot fork and double-spend).
  `try_acquire(mut b, now)`, `try_acquire_n(mut b, now, n)`
  (all-or-nothing; `n` above capacity always fails),
  `available(mut b, now)`, `deficit(mut b, now, n)`,
  `retry_after_ms(mut b, now, n)` (`u64::MAX` when `n` can never fit),
  `reset(mut b, now)`, plus `capacity()` / `refill_per_second()`.
- `RateLimiter.token_bucket(capacity, refill_per_second)` /
  `RateLimiter.fixed_window(limit, window_ms)`; `try_acquire(mut l, now)`,
  `try_acquire_n(mut l, now, n)`, `available(mut l, now)`,
  `deficit(mut l, now, n)`, `retry_after_ms(mut l, now, n)`,
  `reset(mut l, now)`.

### Timeout & fallback

- `TimeoutPolicy.new(timeout_ms)`: `deadline_ms(start)`,
  `is_expired(start, now)`, `remaining_ms(start, now)`. `0` expires at once.
- `run_with_timeout(timeout, now_ms, f) -> Outcome<T, E>` — one attempt,
  classified by the clock on return; a zero timeout never invokes `f`.
- `FallbackPolicy<T>.new(move value)`, `.into_value(move p)`; and
  `run_with_fallback(move fallback, f) -> T`.

### Pipeline (`Pipeline`, `Outcome`, `RejectReason`)

- Builders (move-self; components are taken by `move`):
  `Pipeline.new()` (one attempt, nothing enabled), `with_retry`,
  `with_breaker`, `with_bulkhead`, `with_rate_limiter`, `with_retry_budget`,
  `with_timeout`, `with_timeout_ms`.
- Execution: `execute(mut p, decide, now_ms, sleep_ms_fn, f) needs { std.sys.Random }`,
  `execute_with_fallback(mut p, move fallback, decide, now_ms, sleep_ms_fn, f)`,
  `execute_with_fallback_policy(...)`,
  `execute_with_rng(mut p, decide, now_ms, sleep_ms_fn, mut rng, f)` and
  `execute_with_fallback_with_rng(...)` (explicit jitter generator, no
  entropy needed),
  `execute_recorded(mut p, decide, f)`,
  `execute_recorded_with_fallback(mut p, move fallback, decide, f)`,
  `execute_simple(mut p, f) needs { std.sys.Clock, std.sys.Random }`
  (retries every error — idempotent operations only, see the warning
  above) and `execute_simple_decided(mut p, decide, f)`.
- `Outcome<T, E>`: `Success { value, attempts }`, `Failure { error, attempts }`,
  `Fallback { value, attempts }`, `Rejected { reason }` (attempts `0`),
  `TimedOut { attempts }`; helpers `attempts()`, `is_success()`, `kind()`
  (an `OutcomeKind`: `Success`/`Failure`/`Fallback`/`Rejected`/`TimedOut`).
  `RejectReason`: `CircuitOpen`, `BulkheadFull`, `RateLimited` (+ `message()`).
- Reads: `retry_policy()`, `has_breaker()`, `has_bulkhead()`,
  `has_limiter()`, `has_retry_budget()`, `has_timeout()`,
  `breaker_state_at(p, now)`, `bulkhead_in_flight(p)`,
  `limiter_available(mut p, now)`.

Semantics worth knowing: the limiter is consulted once per execution (not
per attempt); the bulkhead slot and breaker admission span all retries;
a pipeline timeout expiry records a breaker failure (a zero-timeout
expiry that never started records nothing); a granted retry-budget token
is spent when its wait is scheduled, and one success is recorded back
into the budget on overall success (so `RetryBudget.ratio` budgets keep
minting); every wait is clamped to the policy's per-wait cap (else
`MAX_WAIT_MS`); a decision closure that consumes clock time is charged
against the timeout and elapsed budgets.

## Develop

```sh
blood test lib/resilience
blood check lib/resilience
blood lint lib/resilience
```
