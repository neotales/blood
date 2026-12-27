# neotales.resilience

Composes circuit breakers, bulkheads, rate limiting, retry budgets, and time-bounded execution into one pipeline.

[![Neotales](https://github.com/neotales/brand/raw/main/assets/logo.png)](https://github.com/neotales/blood)

[![CI](https://github.com/neotales/blood/actions/workflows/ci.yml/badge.svg?branch=dev)](https://github.com/neotales/blood/actions/workflows/ci.yml)

## Install

```sh
blood pkg add github:neotales/blood@v0.0.3 --path lib/resilience --name neotales.resilience
```

No FFI; depends on `neotales.retry`. See [recipes](docs/recipes.md) and the [reference](docs/reference.md).

## What you can do

**Bound concurrency and request rates.** 🚦 Bulkheads cap in-flight work and queued tickets; limiters shape request rates by token bucket or fixed window.

```blood
let bulkhead = neotales.resilience.Bulkhead.new(4u64, 16u64)
match bulkhead.try_acquire() {
    .Some(permit) => bulkhead.release(permit),
    .None => (),
}
let limiter = neotales.resilience.RateLimiter.token_bucket(100u64, 10u64)
let admitted = limiter.try_acquire(0u64)
```

**Trip a breaker on failures.** 🔁 Consecutive failures or a failure rate open the circuit; half-open probes close it again.

```blood
let b = neotales.resilience.CircuitBreaker.with_threshold(2u64, 1000u64)?
let _one = b.execute_at(0u64, { () -> Result<str, str> => .Err("down") })
let _two = b.execute_at(0u64, { () -> Result<str, str> => .Err("down") })
match b.try_acquire(1000u64) {
    .Some(permit) => {
        b.record_success(1000u64, permit)
        assert b.state_at(1000u64) == neotales.resilience.BreakerState.Closed
    }
    .None => assert false,
}
```

**Compose it all in a pipeline.** `Pipeline.new().with_retry(policy).with_breaker(...)` runs one operation through every stage and reports an `Outcome`.

## Licence

[MIT](../../LICENSE.md)
