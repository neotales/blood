# neotales.resilience (Blood)

Circuit breakers, bulkheads, rate limiters, timeouts, fallbacks, and a
pipeline that composes them around `neotales.retry`. Depends on
`neotales.retry` only. A Blood port of the `neotales-resilience` crate in
`~/work/rs/retry/resilience` (and the `vael:resilience` builtins): same
components and semantics, shaped for Blood values — integrated state is
owned plain values driven with `mut` methods, and time is an injected
`now_ms: u64` (from `neotales.retry.ManualClock`, `std.sys.Clock.Test`, or
`neotales.retry.system_now_ms()`) rather than a stored clock trait object,
so tests advance time explicitly and never sleep.

## Install

This package lives at `lib/resilience` in the `neotales/blood` workspace:

```sh
blood pkg add github:neotales/blood@v0.1.0 --path lib/resilience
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
(`.None` = rejected, `f` not called). Permits a
`BreakerPermit { probe, generation }` remember their generation: settling
a stale permit after a trip/reset is ignored, so a slow completion cannot
close a freshly opened breaker.

**Trip on failure rate instead.** Retain the last `window_size` outcomes
and trip when failures reach `percent` of them (once `min_calls` are in):

```blood
let cfg = neotales.resilience.CircuitBreakerConfig.new(99u64, 500u64)
    .with_failure_rate(4u64, 4u64, 50u64)
let b = neotales.resilience.CircuitBreaker.new(cfg)?
// two failures in the first four outcomes trip the breaker
```

`validate()` reports `ZeroThreshold`, `ZeroWindowSize`,
`BadFailureRate { percent }`, and `ZeroProbes`. Manual control:
`trip(mut b, now_ms)` opens for a full cooldown; `reset(mut b)` closes and
invalidates outstanding permits. `with_half_open_probes(n)` admits `n`
concurrent probes.

**Bound concurrency with a FIFO bulkhead.** `try_acquire` never barges past
a queue; `enqueue` + `poll_queue` promote strictly in order. The
guard-style alternative is `with_permit`, which acquires and releases
around your call so a slot cannot leak.

```blood
pub fn bulkhead_flow() -> u64 {
    let b = neotales.resilience.Bulkhead.new(1u64, 2u64)
    let held = b.try_acquire()
    // enqueue two tickets; releasing `held` then lets the front ticket poll through
    b.queued()
}
```

**Rate limit with a token bucket.** Burst `capacity`, refill
`refill_per_second`; `retry_after_ms` says when the next token lands.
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
a virtual clock that starts at `0` per execution — perfect for retry and
timeout logic in one call, but breaker cooldowns and limiter refills
across calls need `execute` with `now`/`sleep` closures over
`std.sys.Clock.Test` (the sleeper advances the test clock), or
`execute_simple` against the system clock. Timeouts are cooperative:
checked before attempts and before scheduling waits, so an overrunning
call is reported `TimedOut` when it returns, never mid-flight.

Standalone one-shot helpers: `run_with_timeout(timeout, now_fn, f)` and
`run_with_fallback(move fallback, f)`, plus the `TimeoutPolicy` /
`FallbackPolicy<T>` values.

## API overview

### Circuit breaker (`CircuitBreaker`, `CircuitBreakerConfig`, `BreakerPermit`)

- `CircuitBreakerConfig.new(failure_threshold, open_ms)` (consecutive
  mode), `.with_failure_rate(window_size, min_calls, percent)`,
  `.with_half_open_probes(n)`; `validate() -> Option<BreakerError>`.
- `CircuitBreaker.new(config) fails { BreakerError }`,
  `with_threshold(threshold, open_ms)`.
- `try_acquire(mut b, now_ms) -> Option<BreakerPermit>`,
  `record_success/record_failure(mut b, now_ms, permit)`,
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
  `release(mut b, permit) -> bool` (double release is a no-op `false`),
  `is_queued(b, ticket)`.
- Guard form: `with_permit(mut b, f) -> Option<Result<T, E>>`.
- Reads: `in_flight()`, `queued()`, `available_slots()`, `max_concurrent()`,
  `max_queued()`. Zero concurrency + zero queue rejects immediately.

### Rate limiting (`TokenBucket`, `RateLimiter`)

- `TokenBucket.new(capacity, refill_per_second)` — starts full; tokens in
  milli-tokens internally. `try_acquire(mut b, now)`,
  `try_acquire_n(mut b, now, n)` (all-or-nothing), `available(mut b, now)`,
  `deficit(mut b, now, n)`, `retry_after_ms(mut b, now, n)`
  (`u64::MAX` when `n` can never fit), `reset(mut b, now)`.
- `RateLimiter.token_bucket(capacity, refill_per_second)` /
  `RateLimiter.fixed_window(limit, window_ms)`; `try_acquire(mut l, now)`,
  `available(mut l, now)`.

### Timeout & fallback

- `TimeoutPolicy.new(timeout_ms)`: `deadline_ms(start)`,
  `is_expired(start, now)`, `remaining_ms(start, now)`. `0` expires at once.
- `run_with_timeout(timeout, now_fn, f) -> Outcome<T, E>` — one attempt,
  classified by the clock on return.
- `FallbackPolicy<T>.new(move value)`, `.into_value(move p)`; and
  `run_with_fallback(move fallback, f) -> Result<T, E>`.

### Pipeline (`Pipeline`, `Outcome`, `RejectReason`)

- Builders (move-self; components are taken by `move`):
  `Pipeline.new()` (one attempt, nothing enabled), `with_retry`,
  `with_breaker`, `with_bulkhead`, `with_rate_limiter`, `with_retry_budget`,
  `with_timeout`, `with_timeout_ms`.
- Execution: `execute(mut p, decide, now_fn, sleep_fn, f)`,
  `execute_with_fallback(mut p, move fallback, decide, now_fn, sleep_fn, f)`,
  `execute_with_fallback_policy(...)`, `execute_recorded(mut p, decide, f)`,
  `execute_recorded_with_fallback(mut p, move fallback, decide, f)`,
  `execute_simple(mut p, f) needs { std.sys.Clock }`.
- `Outcome<T, E>`: `Success { value, attempts }`, `Failure { error, attempts }`,
  `Fallback { value, attempts }`, `Rejected { reason }` (attempts `0`),
  `TimedOut { attempts }`; helpers `attempts()`, `is_success()`.
  `RejectReason`: `CircuitOpen`, `BulkheadFull`, `RateLimited` (+ `message()`).
- Reads: `retry_policy()`, `has_breaker()`, `breaker_state_at(p, now)`,
  `bulkhead_in_flight(p)`, `limiter_available(mut p, now)`.

Semantics worth knowing: the limiter is consulted once per execution (not
per attempt); the bulkhead slot and breaker admission span all retries;
a pipeline timeout expiry records a breaker failure; a granted retry-budget
token is spent when its wait is scheduled.

## Develop

```sh
blood test lib/resilience
blood check lib/resilience
blood lint lib/resilience
```
