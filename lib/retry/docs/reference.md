# neotales.retry reference

Package `neotales.retry` provides policy values (`policy.blood`), backoff schedules (`backoff.blood`), budgets (`budget.blood`), a deterministic PRNG (`prng.blood`), and clock helpers (`clock.blood`). Every wait value is milliseconds.

## Policies and runners

`RetryPolicy.new(max_attempts, backoff)`, `standard()` (3 attempts, exponential 100 to 2000 ms), getters `max_attempts()`, `backoff()`, `max_elapsed_ms()`, `max_wait_ms()`, `max_retry_after_ms()`, `delays()`; builders `with_max_attempts`, `with_backoff`, `with_max_elapsed_ms`, `with_max_wait_ms`, `with_max_retry_after_ms`, `without_max_elapsed_ms`, `without_max_wait_ms`; checked forms `try_with_max_attempts`, `try_with_backoff`; `validate()` returning `Option<PolicyError>` (`ZeroAttempts`, `MaxBelowBase { base_ms, max_ms }`).

Runners: `retry_call(policy, f)`, `retry_call_if(policy, predicate, f)`, `retry_call_decided(policy, decide, f)`, `retry_call_seeded(policy, seed, f)`, `retry_call_decided_seeded(policy, seed, decide, f)` returning `Result<T, E>`; `retry_call_recorded(policy, f)`, `retry_call_recorded_decided(policy, decide, f)`, `retry_call_recorded_with_budget(policy, budget, decide, f)`, `retry_call_with(policy, decide, now_ms_fn, sleep_ms_fn, rng, f)`, `retry_call_with_budget(policy, budget, decide, now_ms_fn, sleep_ms_fn, rng, f)` returning `RetryReport<T, E>` (`outcome`, `attempts`, `waits_ms`, `total_wait_ms`, `is_ok()`, `is_err()`). `RetryDecision.Retry`, `RetryAfter { after_ms }`, `Abort`. `RECORDED_SEED` pins recorded-run jitter.

## Backoff, budget, PRNG, clock

`Backoff.fixed(delay_ms)`, `linear(base_ms, step_ms, max_ms)`, `exponential(base_ms, max_ms)`, `full_jitter(base_ms, max_ms)`, `equal_jitter(base_ms, max_ms)`, `decorrelated_jitter(base_ms, max_ms)`; readers `base_ms()`, `max_ms()`, `is_jittered()`, `validate()`. `DelaySequence.new(backoff)`, `next_delay(mut rng)`, `next_with_draw(draw)`, `peek_with_draw(draw)`, `backoff()`, `waits_emitted()`.

`RetryBudget.token_bucket(capacity_tokens, refill_per_second)`, `RetryBudget.ratio(num, den, burst_tokens)`; `try_acquire(now_ms)`, `available(now_ms)`, `available_milli(now_ms)`, `record_success(now_ms)`, `retries_granted()`, `successes()`, `capacity_tokens()`, `is_ratio()`.

`Prng.new(seed)`, `Prng.from_seed(seed)`, `next()`, `next_u64()`, `state()`, `below(bound)`; `between_ms(low, high, draw)`. `ManualClock.new(start_ms)`, `zero()`, `now_ms()`, `advance(by_ms)`, `set(now_ms)`, `elapsed_since(earlier_ms)`; `system_now_ms()` and `sleep_ms(ms)` (needs `std.sys.Clock`, clamped at `MAX_WAIT_MS`).

## Supported vs not yet supported

| Supported | Not yet supported |
| --- | --- |
| Fixed, linear, exponential, full-jitter, equal-jitter and decorrelated-jitter schedules | Custom schedule types (compose a `DelaySequence` from draws instead) |
| Per-error decisions including server `RetryAfter` hints with caps | Parsing HTTP `Retry-After` headers (pass `after_ms` yourself) |
| Attempt caps, elapsed caps, per-wait and RetryAfter caps | Hedged requests or parallel attempts |
| Token-bucket and success-ratio retry budgets | Budgets shared across processes |
| Recorded/virtual-time runners for exact assertions, seeded deterministic jitter | Adaptive concurrency limits |
| Manual clock and PRNG for injected-time runners | Reading policy from files or environment |
