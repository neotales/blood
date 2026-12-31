# neotales.resilience recipes

Examples use Blood 0.0.29 and the exported API of `neotales.resilience`. Time is always an explicit `now_ms` argument (or a caller-supplied clock function), so recipes are deterministic. Tests live in `src/resilience_tests.blood` and `src/consumer_tests.blood`.

## Trip and recover a circuit breaker

```blood
pub fn breaker_flow() -> bool fails { neotales.resilience.BreakerError } {
    let b = neotales.resilience.CircuitBreaker.with_threshold(2u64, 1000u64)?
    let _one = b.execute_at(0u64, { () -> Result<str, str> => .Err("down") })
    let _two = b.execute_at(0u64, { () -> Result<str, str> => .Err("down") })
    assert b.state_at(0u64) == neotales.resilience.BreakerState.Open
    match b.try_acquire(1000u64) {
        .Some(permit) => {
            b.record_success(1000u64, permit)
            b.state_at(1000u64) == neotales.resilience.BreakerState.Closed
        }
        .None => false,
    }
}
```

`execute_at(now_ms, f)` admits through the breaker and records the outcome; it returns `Option<Result<T, E>>` (`.None` when the breaker refuses). Manual admission: `try_acquire(now_ms)` returns `Option<BreakerPermit>`; settle it with `record_success(now_ms, permit)`, `record_failure(now_ms, permit)`, or `ignore(permit)` (returns whether the permit was still current). `trip(now_ms)` opens manually and `reset()` closes and clears counters; both invalidate outstanding permits. Readers: `state()`, `state_at(now_ms)`, `consecutive_failures()`, `window_calls()`, `probes_in_flight()`, `config()`.

Configure with `CircuitBreakerConfig.new(failure_threshold, open_ms)`, then `with_half_open_probes(n)` (default 1) or `with_failure_rate(window_size, min_calls, percent)` to trip on a rate instead of a consecutive run; `validate()` returns `Option<BreakerError>` and `CircuitBreaker.new(config)` fails with it. States: `BreakerState.Closed`, `.Open`, `.HalfOpen`. Errors: `BreakerError.ZeroThreshold`, `ZeroWindowSize`, `BadFailureRate { percent }`, `ZeroProbes`, `MinCallsExceedsWindow { min_calls, window_size }`, with `message()`.

## Bound concurrent work with a bulkhead

```blood
let bulkhead = neotales.resilience.Bulkhead.new(2u64, 1u64)
assert bulkhead.available_slots() == 2u64
match bulkhead.try_acquire() {
    .Some(permit) => {
        assert bulkhead.in_flight() == 1u64
        assert bulkhead.release(permit)
    }
    .None => assert false,
}
match bulkhead.enqueue() {
    .Some(ticket) => match bulkhead.poll_queue(ticket) {
        .Some(permit) => bulkhead.release(permit),
        .None => (),
    },
    .None => (),
}
```

`enqueue()` returns `Option<BulkheadTicket>` (`.None` when the queue is full); `poll_queue(ticket)` promotes a queued ticket to `Option<BulkheadPermit>` when a slot frees; `cancel(ticket)` removes it. `is_queued(ticket)`, `queued()`, `in_flight()`, `max_concurrent()`, and `max_queued()` report state. The one-shot form runs a closure under a permit:

```blood
let outcome = bulkhead.with_permit({ () -> Result<str, str> => .Ok("done") })
```

## Limit request rates

```blood
let bucket = neotales.resilience.TokenBucket.new(10u64, 100u64)
assert bucket.try_acquire(0u64)
assert bucket.try_acquire_n(0u64, 9u64)
assert !bucket.try_acquire(0u64)
assert bucket.deficit(0u64, 5u64) == 5u64
assert bucket.retry_after_ms(0u64, 5u64) == 50u64
bucket.reset(0u64)
let limiter = neotales.resilience.RateLimiter.fixed_window(100u64, 1000u64)
assert limiter.try_acquire(0u64)
let bucket_limiter = neotales.resilience.RateLimiter.token_bucket(100u64, 10u64)
```

`TokenBucket.new(capacity, refill_per_second)`, `RateLimiter.token_bucket(capacity, refill_per_second)`, and `RateLimiter.fixed_window(limit, window_ms)` are the constructors. Readers and mutators: `try_acquire(now_ms)`, `try_acquire_n(now_ms, n)`, `available(now_ms)`, `deficit(now_ms, n)`, `retry_after_ms(now_ms, n)`, `reset(now_ms)`, plus `capacity()` and `refill_per_second()` on `TokenBucket`. A refill of 0 per second makes the bucket a fixed allowance.

## Compose a pipeline

```blood
pub fn pipeline_flow() -> neotales.resilience.Outcome<str, str> fails { neotales.resilience.BreakerError } {
    let retry = neotales.retry.RetryPolicy.new(3u64, neotales.retry.Backoff.fixed(10u64))?
    let pipe = neotales.resilience.Pipeline.new()
        .with_retry(retry)
        .with_breaker(move neotales.resilience.CircuitBreaker.with_threshold(2u64, 1000u64)?)
    let calls = 0u64
    pipe.execute_recorded(
        { (_e: str, _attempt: u64, _delay: u64) -> neotales.retry.RetryDecision => neotales.retry.RetryDecision.Retry },
        { () -> Result<str, str> => { calls = calls + 1u64; if calls < 3u64 { .Err("busy") } else { .Ok("done") } } },
    )
}
```

`execute_recorded(decide, f)` runs without sleeping and returns an `Outcome`: `.Success { value, attempts }`, `.Failure { error, attempts }`, `.Fallback { value, attempts }`, `.Rejected { reason }`, or `.TimedOut { attempts }`, classified with `Outcome.kind()`, `Outcome.attempts()`, and `Outcome.is_success()`. Rejection reasons: `RejectReason.CircuitOpen`, `.BulkheadFull`, `.RateLimited` (with `message()`).

Pipeline builders: `with_retry(policy)`, `with_retry_budget(budget)`, `with_breaker(breaker)`, `with_bulkhead(bulkhead)`, `with_rate_limiter(limiter)`, `with_timeout(policy)`, `with_timeout_ms(ms)`. Presence and state readers: `has_breaker()`, `has_bulkhead()`, `has_limiter()`, `has_retry_budget()`, `has_timeout()`, `retry_policy()`, `breaker_state_at(now_ms)`, `bulkhead_in_flight()`, `limiter_available(now_ms)`.

Execution variants: `execute(decide, now_ms_fn, sleep_ms_fn, f)` and `execute_with_rng(..., rng, f)` (need `std.sys.Random`) for real sleeping; `execute_simple(f)` (needs Clock and Random) retries every error, so use it only for idempotent work; `execute_simple_decided(decide, f)` for per-error decisions. Fallback variants: `execute_with_fallback(fallback, decide, now_ms_fn, sleep_ms_fn, f)`, `execute_recorded_with_fallback(fallback, decide, f)`, and `execute_with_fallback_policy(FallbackPolicy.new(value), ...)`; `FallbackPolicy.into_value()` unwraps. Standalone helpers: `run_with_timeout(timeout, now_ms_fn, f)` and `run_with_fallback(fallback, f)`.

## Timeouts

```blood
let timeout = neotales.resilience.TimeoutPolicy.new(120u64)
assert timeout.deadline_ms(1000u64) == 1120u64
assert timeout.is_expired(1000u64, 1120u64)
assert timeout.remaining_ms(1000u64, 1050u64) == 70u64
let pipe = neotales.resilience.Pipeline.new()
    .with_retry(neotales.retry.RetryPolicy.new(3u64, neotales.retry.Backoff.fixed(10u64))?)
    .with_timeout_ms(120u64)
```

A timeout of 0 disables the deadline. When the deadline elapses mid-flight the outcome is `.TimedOut`; with a fallback configured, the fallback value is returned instead (and the failure is still recorded on the breaker).
