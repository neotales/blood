# neotales.resilience

Compose circuit breakers, bulkheads, rate limiting, and time-bounded execution.

[![Neotales](https://github.com/neotales/brand/raw/main/assets/logo.png)](https://github.com/neotales/blood)

[![CI](https://github.com/neotales/blood/actions/workflows/ci.yml/badge.svg?branch=dev)](https://github.com/neotales/blood/actions/workflows/ci.yml)

## Install

```sh
blood pkg add github:neotales/blood@v0.0.3 --path lib/resilience --name neotales.resilience
```

No FFI; depends on neotales.retry.

## What you can do

- 🚦 Bound concurrency and request rates.
- 🔁 Retry eligible failures with breaker and budget controls.

## Example

```blood
pub fn breaker_flow() -> bool fails { neotales.resilience.BreakerError } {
    let b = neotales.resilience.CircuitBreaker.with_threshold(2u64, 1000u64)?
    let _one = b.execute_at(0u64, { () -> Result<str, str> => .Err("down") })
    let _two = b.execute_at(0u64, { () -> Result<str, str> => .Err("down") })
    match b.try_acquire(1000u64) {
        .Some(permit) => {
            b.record_success(1000u64, permit)
            b.state_at(1000u64) == neotales.resilience.BreakerState.Closed
        }
        .None => false,
    }
}
```

`execute_simple` retries every error; use it only for idempotent work. Prefer a decision-based execution method when only selected failures are retryable.

## Licence

Licensed under [MIT](../../LICENSE.md).
