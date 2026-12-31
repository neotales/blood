# neotales.retry recipes

Examples use Blood 0.0.29 and the exported API of `neotales.retry`. Tests live in `src/retry_tests.blood`.

## Retry until it succeeds, recording every wait

```blood
let policy = neotales.retry.RetryPolicy.new(3u64, neotales.retry.Backoff.fixed(10u64))?
let report = neotales.retry.retry_call_recorded(
    policy,
    { () -> Result<str, str> => .Err("busy") },
)
assert report.attempts == 3u64
assert report.waits_ms == [10u64, 10u64]
assert report.total_wait_ms == 20u64
assert report.is_err()
```

`RetryReport` fields: `outcome` (`Result<T, E>`), `attempts`, `waits_ms`, `total_wait_ms`; predicates `is_ok()` and `is_err()`. Recorded runners never sleep and seed jitter deterministically (`RECORDED_SEED`), so assertions on `waits_ms` are exact for non-jittered schedules.

## Choose backoff schedules

```blood
let fixed = neotales.retry.Backoff.fixed(7u64)
let linear = neotales.retry.Backoff.linear(10u64, 5u64, 22u64)
let exponential = neotales.retry.Backoff.exponential(10u64, 50u64)
let full = neotales.retry.Backoff.full_jitter(10u64, 100u64)
let equal = neotales.retry.Backoff.equal_jitter(10u64, 100u64)
let decorrelated = neotales.retry.Backoff.decorrelated_jitter(10u64, 1000u64)
let seq = neotales.retry.DelaySequence.new(exponential)
let waits = seq.peek_with_draw(0u64)
```

Exact sequences with explicit draws: fixed gives `[7, 7, 7]`; linear gives `[10, 15, 20, 22, 22]`; exponential gives `[10, 20, 40, 50, 50]`; full jitter with maximum draws gives the doubling ceiling and with zero draws gives zeroes; equal jitter floors at half the ceiling; decorrelated jitter grows from the previous wait (maximum draws: `[30, 90]` from base 10). `DelaySequence.next_with_draw(draw)` advances with a caller draw, `next_delay(mut rng)` draws from a `Prng`, `backoff()` reads the schedule, and `waits_emitted()` counts emitted waits. Schedule readers: `base_ms()`, `max_ms()`, `is_jittered()`, `validate()` (`Option<PolicyError>`).

## Decide per error

```blood
let policy = neotales.retry.RetryPolicy.new(3u64, neotales.retry.Backoff.exponential(10u64, 100u64))?
let report = neotales.retry.retry_call_recorded_decided(
    policy,
    { (error: str, attempt: u64, _delay: u64) -> neotales.retry.RetryDecision =>
        if error == "fatal" { neotales.retry.RetryDecision.Abort }
        else if attempt == 1u64 { neotales.retry.RetryDecision.RetryAfter { after_ms: 80u64 } }
        else { neotales.retry.RetryDecision.Retry }
    },
    { () -> Result<str, str> => .Err("busy") },
)
assert report.waits_ms == [80u64, 20u64]
```

`RetryDecision.Retry` uses the policy delay. `RetryAfter { after_ms }` waits `max(policy_delay, after_ms)`, clamped by the policy wait cap, without consuming a random draw. `Abort` returns the error immediately and consumes neither a backoff step nor a draw. The decide closure receives `(error, attempt, delay)` where attempt is the just-failed attempt number.

## Bound elapsed time and wait caps

```blood
let policy = neotales.retry.RetryPolicy.standard()
    .with_max_attempts(5u64)
    .with_backoff(neotales.retry.Backoff.fixed(3u64))
    .with_max_elapsed_ms(250u64)
    .with_max_wait_ms(50u64)
    .with_max_retry_after_ms(90u64)
assert policy.max_attempts() == 5u64
assert policy.backoff() == neotales.retry.Backoff.fixed(3u64)
assert policy.max_elapsed_ms() == .Some(250u64)
assert policy.validate() == .None
let cleared = policy.without_max_elapsed_ms().without_max_wait_ms()
assert cleared.max_wait_ms() == .None
```

`RetryPolicy.standard()` is 3 attempts with `Backoff.exponential(100u64, 2000u64)`. `RetryPolicy.new(max_attempts, backoff)` fails `PolicyError.ZeroAttempts` for zero attempts and `PolicyError.MaxBelowBase { base_ms, max_ms }` when a capped maximum is below its base, each with `message()`. The infallible `with_max_attempts` / `with_backoff` builders leave validation to `validate()`; the `try_with_*` forms fail immediately.

## Run for real, or record with a budget

Real-time runners need `std.sys.Clock` (and `std.sys.Random` unless seeded) and return only the `Result`:

```blood
pub fn live() -> Result<str, str> needs { std.sys.Clock, std.sys.Random } {
    let policy = neotales.retry.RetryPolicy.standard()
    neotales.retry.retry_call(policy, { () -> Result<str, str> => .Ok("done") })
}

pub fn seeded() -> Result<str, str> needs { std.sys.Clock } {
    let policy = neotales.retry.RetryPolicy.standard()
    neotales.retry.retry_call_seeded(policy, 42u64, { () -> Result<str, str> => .Ok("done") })
}
```

`retry_call_if(policy, retry_if, f)` retries only when the predicate accepts the error. `retry_call_decided` and `retry_call_decided_seeded` are the per-decision real-time forms. Fully injected time and randomness: `retry_call_with(policy, decide, now_ms_fn, sleep_ms_fn, rng, f)` and `retry_call_with_budget(policy, budget, decide, now_ms_fn, sleep_ms_fn, rng, f)` return a `RetryReport` and never touch the system clock.

## Share a retry budget

```blood
let budget = neotales.retry.RetryBudget.token_bucket(2u64, 0u64)
let policy = neotales.retry.RetryPolicy.new(4u64, neotales.retry.Backoff.fixed(1u64))?
let report = neotales.retry.retry_call_recorded_with_budget(
    policy,
    budget,
    { (_e: str, _attempt: u64, _delay: u64) -> neotales.retry.RetryDecision => neotales.retry.RetryDecision.Retry },
    { () -> Result<str, str> => .Err("busy") },
)
assert report.attempts == 3u64
```

A token bucket of 2 grants 2 retries (3 attempts total). `RetryBudget.ratio(num, den, burst_tokens)` instead grants one retry per `num/den` successes (recording successes with `record_success(now_ms)`), capped by the burst allowance. Readers: `try_acquire(now_ms)`, `available(now_ms)`, `available_milli(now_ms)`, `retries_granted()`, `successes()`, `capacity_tokens()`, `is_ratio()`.

## Drive delays and clocks by hand

```blood
let rng = neotales.retry.Prng.from_seed(42u64)
let first = rng.next()
assert rng.below(17u64) < 17u64
let clock = neotales.retry.ManualClock.new(1000u64)
assert clock.now_ms() == 1000u64
clock.advance(50u64)
assert clock.elapsed_since(1000u64) == 50u64
clock.set(2000u64)
assert neotales.retry.ManualClock.zero().now_ms() == 0u64
pub fn nap() needs { std.sys.Clock } { neotales.retry.sleep_ms(5u64) }
pub fn now() -> u64 needs { std.sys.Clock } { neotales.retry.system_now_ms() }
```

`Prng.new(seed)` / `Prng.from_seed(seed)` are the same deterministic generator; `next()` and its alias `next_u64()` advance it, `state()` snapshots it for resumption, and `below(bound)` returns a value in `0..<bound` (0 for bound 0). `between_ms(low, high, draw)` maps a draw into a millisecond range by clamping. `sleep_ms` clamps to `MAX_WAIT_MS` (4000000000000) because `std.time.Duration` counts nanoseconds in an `i64`.
