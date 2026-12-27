# neotales.resilience reference

Package `neotales.resilience` composes `neotales.retry` policies with admission control: `CircuitBreaker` (`breaker.blood`), `Bulkhead` (`bulkhead.blood`), `RateLimiter` / `TokenBucket` (see `limiter.blood`), and the composed `Pipeline` (`policy.blood`). All time is caller-supplied milliseconds.

## Components

- `CircuitBreaker.with_threshold(failure_threshold, open_ms)`, `CircuitBreaker.new(config)`; `CircuitBreakerConfig.new(failure_threshold, open_ms)`, `with_half_open_probes(n)`, `with_failure_rate(window_size, min_calls, percent)`, `validate()` returning `Option<BreakerError>`. Admission: `try_acquire(now_ms)`, `execute_at(now_ms, f)`. Settlement: `record_success`, `record_failure`, `ignore(permit)`, `trip(now_ms)`, `reset()`. Readers: `state()`, `state_at(now_ms)`, `consecutive_failures()`, `window_calls()`, `probes_in_flight()`, `config()`. States: `BreakerState.Closed`, `Open`, `HalfOpen`.
- `Bulkhead.new(max_concurrent, max_queued)`; `try_acquire()`, `enqueue()`, `poll_queue(ticket)`, `cancel(ticket)`, `release(permit)`, `is_queued(ticket)`, `with_permit(f)`; readers `available_slots()`, `in_flight()`, `queued()`, `max_concurrent()`, `max_queued()`. Tickets and permits: `BulkheadTicket`, `BulkheadPermit`.
- `RateLimiter.token_bucket(capacity, refill_per_second)`, `RateLimiter.fixed_window(limit, window_ms)`; `TokenBucket.new(capacity, refill_per_second)`. Both offer `try_acquire(now_ms)`, `try_acquire_n(now_ms, n)`, `available(now_ms)`, `deficit(now_ms, n)`, `retry_after_ms(now_ms, n)`, `reset(now_ms)`; `TokenBucket` also offers `capacity()` and `refill_per_second()`.

## Pipeline

`Pipeline.new()` (one attempt, no components, no timeout) with builders `with_retry`, `with_retry_budget`, `with_breaker`, `with_bulkhead`, `with_rate_limiter`, `with_timeout`, `with_timeout_ms`. Runners: `execute`, `execute_with_rng`, `execute_with_fallback`, `execute_with_fallback_with_rng`, `execute_with_fallback_policy`, `execute_simple`, `execute_simple_decided` (real-time variants need `std.sys.Clock` / `std.sys.Random` as listed in source), and the recorded (non-sleeping) `execute_recorded`, `execute_recorded_with_fallback`. Results: `Outcome.Success`, `Failure`, `Fallback`, `Rejected { reason }`, `TimedOut { attempts }` with `kind()`, `attempts()`, `is_success()`; `OutcomeKind.Success`, `Failure`, `Fallback`, `Rejected`, `TimedOut`. `FallbackPolicy.new(value)`, `into_value()`. `TimeoutPolicy.new(timeout_ms)`, `deadline_ms(start_ms)`, `remaining_ms(start_ms, now_ms)`, `is_expired(start_ms, now_ms)`. Free helpers: `run_with_timeout(timeout, now_ms_fn, f)`, `run_with_fallback(fallback, f)`.

## Supported vs not yet supported

| Supported | Not yet supported |
| --- | --- |
| Circuit breaker by consecutive failures or failure-rate window, half-open probes with configurable concurrency | Sliding time windows (the rate window is outcome-count based) |
| Bulkhead with bounded queue and ticket polling | Priority queues or per-key bulkheads in one value |
| Token-bucket and fixed-window rate limiting with deficit and retry-after reads | Distributed/shared limiters across processes |
| Pipeline composition of retry, budget, breaker, bulkhead, limiter and timeout | Async execution; the pipeline runs closures synchronously |
| Recorded (non-sleeping) execution for tests, fallback values, rejection reasons | Background/activity-based timeouts; timeouts are deadline checks between attempts |
| Explicit `now_ms` everywhere (no hidden clock reads) | Jitter beyond what `neotales.retry` policies provide |
