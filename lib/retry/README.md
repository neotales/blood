# neotales.retry (Blood)

Immutable retry policies with fixed, linear, exponential, and jittered
backoff, elapsed-time budgets, and retry budgets that stop retry storms.
Zero dependencies. A Blood port of
[`neotales-retry`](https://github.com/neotales/rs-retry) (the Rust crate in
`~/work/rs/retry/retry`) with matching semantics: millisecond waits, an
attempt cap that counts the first try, server `RetryAfter` minimums that do
not perturb backoff state, and full/equal/decorrelated jitter.

Time is always injected: policies read no clock themselves. Production runs
sleep on `std.sys.Clock`; tests run on a virtual clock with zero real
sleeping (`retry_call_recorded*`) or on `std.sys.Clock.Test`.

## Install

This package lives at `lib/retry` in the `neotales/blood` workspace:

```sh
blood pkg add github:neotales/blood@v0.1.0 --path lib/retry
```

Examples below are from a consuming package, so names carry the
`neotales.retry.` prefix (as in `lib/resilience`, which depends on this
package).

## Examples

**Retry a transient failure on the virtual clock.** Recorded runs never
sleep: waits are collected into the report, and the elapsed budget measures
virtual time. This is the deterministic shape to use in unit tests.

```blood
pub fn flaky(calls: u64) -> neotales.retry.RetryReport<str, str> fails { neotales.retry.PolicyError } {
    let policy = neotales.retry.RetryPolicy.new(3u64, neotales.retry.Backoff.fixed(10u64))?
    let n = calls
    neotales.retry.retry_call_recorded(policy, { () -> Result<str, str> => { n = n + 1u64; if n < 3u64 { .Err("busy") } else { .Ok("done") } } })
}
// flaky(0u64).outcome == .Ok("done")
// flaky(0u64).attempts == 3u64
// flaky(0u64).waits_ms == [10u64, 10u64]
```

(In real code the counter lives in your own state; the closure above is
the test-friendly form.)

**Respect a server's minimum wait.** `RetryAfter` takes the larger of the
policy delay and the server minimum, without feeding back into the backoff
sequence — the exponential schedule still produces 10, 20, … underneath.

```blood
pub fn honour_retry_after() -> Vec<u64> fails { neotales.retry.PolicyError } {
    let policy = neotales.retry.RetryPolicy.new(3u64, neotales.retry.Backoff.exponential(10u64, 100u64))?
    let report = neotales.retry.retry_call_recorded_decided(
        policy,
        { (_e: str, attempt: u64, _delay: u64) -> neotales.retry.RetryDecision => if attempt == 1u64 { neotales.retry.RetryDecision.RetryAfter { after_ms: 80u64 } } else { neotales.retry.RetryDecision.Retry } },
        { () -> Result<str, str> => .Err("busy") },
    )
    report.waits_ms
}
// honour_retry_after() == [80u64, 20u64]
```

**Inspect jittered delays deterministically.** `DelaySequence` is the
reusable backoff state; feed it explicit draws (`next_with_draw`) or a
seeded `Prng` (`next_delay`) for exact sequences in tests.

```blood
pub fn jitter_ceiling() -> Vec<u64> {
    let seq = neotales.retry.DelaySequence.new(neotales.retry.Backoff.full_jitter(10u64, 100u64))
    [seq.next_with_draw(10u64), seq.next_with_draw(20u64), seq.next_with_draw(40u64)]
}
// jitter_ceiling() == [10u64, 20u64, 40u64]

pub fn reproducible() -> bool {
    let a = neotales.retry.DelaySequence.new(neotales.retry.Backoff.decorrelated_jitter(100u64, 10000u64))
    let b = neotales.retry.DelaySequence.new(neotales.retry.Backoff.decorrelated_jitter(100u64, 10000u64))
    let rng_a = neotales.retry.Prng.new(2024u64)
    let rng_b = neotales.retry.Prng.new(2024u64)
    a.next_delay(mut rng_a) == b.next_delay(mut rng_b)
}
// reproducible() == true
```

**Bound total elapsed time.** A wait that would cross `max_elapsed_ms` is
refused up front; a zero budget still allows the first attempt.

```blood
pub fn bounded() -> u64 fails { neotales.retry.PolicyError } {
    let policy = neotales.retry.RetryPolicy.new(9u64, neotales.retry.Backoff.fixed(10u64))?.with_max_elapsed_ms(25u64)
    neotales.retry.retry_call_recorded(policy, { () -> Result<str, str> => .Err("x") }).attempts
}
// bounded() == 3u64   // waits at 0→10 and 10→20 fit; the next 20→30 does not
```

**Stop retry storms with a budget.** One token per retry; a token bucket
refills over injected-clock time, a ratio budget mints one retry per
`den/num` recorded successes (Finagle-style). The budget is consulted
before each retry and records one success when a run succeeds.

```blood
pub fn budgeted() -> u64 fails { neotales.retry.PolicyError } {
    let policy = neotales.retry.RetryPolicy.new(6u64, neotales.retry.Backoff.fixed(5u64))?
    let budget = neotales.retry.RetryBudget.token_bucket(2u64, 0u64)
    let report = neotales.retry.retry_call_recorded_with_budget(policy, mut budget, { (_e: str, _attempt: u64, _delay: u64) -> neotales.retry.RetryDecision => neotales.retry.RetryDecision.Retry }, { () -> Result<str, str> => .Err("x") })
    budget.retries_granted() + report.attempts
}
// budgeted() == 5u64   // 2 retries granted, 3 attempts made
```

**Run for real.** `retry_call` sleeps on `std.sys.Clock` and seeds jitter
from it. Roots provide the clock (`provide { std.sys.Host }`); tests can
provide `std.sys.Clock.Fixed` (sleeps return instantly, `now` stays 0):

```blood
pub fn live() -> Result<str, str> needs { std.sys.Clock } fails { neotales.retry.PolicyError } {
    let policy = neotales.retry.RetryPolicy.new(3u64, neotales.retry.Backoff.fixed(10u64))?
    neotales.retry.retry_call(policy, refresh)
}
// `retry_if` variant: neotales.retry.retry_call_if(policy, { (e: str) -> bool => e != "fatal" }, refresh)
```

For fully injected effects (your own clock + sleeper closures), use
`retry_call_with(policy, decide, now_ms, sleep_ms, rng, f)`, which returns
a `RetryReport` and reads the clock before scheduling and after sleeping,
so an oversleeping sleeper still refuses the next attempt.

## API overview

### Backoff (`Backoff`, `DelaySequence`)

- Shapes (all milliseconds): `fixed(delay)`, `linear(base, step, max)`,
  `exponential(base, max)`, `full_jitter(base, max)` (uniform over a
  doubling ceiling), `equal_jitter(base, max)` (half the ceiling plus a
  uniform draw over the other half), `decorrelated_jitter(base, max)`
  (uniform in `base..=min(max, 3 * previous_wait)`).
- Reads: `base_ms()`, `max_ms()`, `validate()` (capped shapes refuse
  `max < base` with `PolicyError.MaxBelowBase`).
- `DelaySequence.new(backoff)`: `next_delay(mut seq, mut rng)`,
  `next_with_draw(mut seq, draw)` (the deterministic seam),
  `waits_emitted()`, `backoff()`. `RetryAfter` waits never feed back into
  sequence state.
- `between_ms(low, high, draw)`: inclusive scaling of one draw, floored at
  `low` for inverted ranges.

### Determinism (`Prng`, `ManualClock`)

- `Prng` is splitmix64: `new`/`from_seed`, `next`/`next_u64`,
  `below(bound)` (`0` bound returns `0`), `state()` for checkpointing.
  Same seed, same stream. Not cryptographic.
- `ManualClock` is a plain `u64` ms value: `new(start)`, `zero()`,
  `now_ms()`, `advance(ms)`, `set(ms)`, `elapsed_since(ms)`. Pass readings
  to budgets and breakers; closures passed to `retry_call_with` normally
  read `std.sys.Clock.Test` instead.
- `system_now_ms()` / `sleep_ms(ms)` wrap `std.sys.Clock`
  (`needs { std.sys.Clock }`); sleeps clamp to what `std.time.Duration`
  can represent.

### Policy (`RetryPolicy`, `RetryDecision`, `PolicyError`)

- `RetryPolicy.new(max_attempts, backoff) fails { PolicyError }` —
  `ZeroAttempts`, `MaxBelowBase { base_ms, max_ms }` (see `message()`).
- `RetryPolicy.standard()`: 3 attempts, exponential 100 ms → 2 s.
- Builders (move-self, unchecked — call `validate()`): `with_max_attempts`,
  `with_backoff`, `with_max_elapsed_ms`, `without_max_elapsed_ms`.
- Reads: `max_attempts()`, `backoff()`, `max_elapsed_ms() -> Option<u64>`,
  `validate()`, `delays()`.
- `RetryDecision`: `Retry`, `RetryAfter { after_ms }` (wait is the max of
  policy delay and `after_ms`), `Abort`.

### Execution

All runners call the operation at most `max_attempts` times (a builder-made
`0` is clamped to `1` at run time), return the last error unchanged, and
consult the decision closure only when another attempt is allowed. The
error is borrowed for the decision; waits are recorded in order.

- `retry_call(policy, f) -> Result<T, E> needs { Clock }` — real sleep,
  retry everything, clock-seeded jitter.
- `retry_call_decided(policy, decide, f)` / `retry_call_if(policy, retry_if, f)`
  — real-sleep variants with a decision or predicate.
- `retry_call_with(policy, decide, now_ms, sleep_ms, rng, f) -> RetryReport`
  — fully injected effects.
- `retry_call_recorded(policy, f)` / `retry_call_recorded_decided(policy, decide, f)`
  — virtual clock (starts `0`, advances by waits), zero sleeping, jitter
  seeded with `RECORDED_SEED`. The unit-test workhorse.
- `retry_call_with_budget(policy, mut budget, ...)` /
  `retry_call_recorded_with_budget(policy, mut budget, decide, f)` — budget
  consulted before each retry; one success recorded on completion.
- `RetryReport { outcome, attempts, waits_ms, total_wait_ms }` with
  `is_ok()`/`is_err()`.

### Budget (`RetryBudget`)

- `token_bucket(capacity, refill_per_second)`: starts full; `0` capacity
  denies all. `ratio(num, den, burst)`: each `record_success` mints
  `num/den` tokens up to `burst` (`den == 0` clamps to `1`).
- `try_acquire(mut b, now_ms) -> bool` (one token), `record_success(mut b, now_ms)`,
  `available(mut b, now_ms)`, `available_milli(mut b, now_ms)`,
  `retries_granted()`, `successes()`, `capacity_tokens()`, `is_ratio()`.

## Develop

```sh
blood test lib/retry
blood check lib/retry
blood lint lib/retry
```
