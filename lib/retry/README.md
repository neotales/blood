# neotales.retry

Retry policies with bounded backoff schedules, injected time, and optional retry budgets.

[![Neotales](https://github.com/neotales/brand/raw/main/assets/logo.png)](https://github.com/neotales/blood)

[![CI](https://github.com/neotales/blood/actions/workflows/ci.yml/badge.svg?branch=dev)](https://github.com/neotales/blood/actions/workflows/ci.yml)

## Install

```sh
blood pkg add github:neotales/blood@v0.0.3 --path lib/retry --name neotales.retry
```

No dependencies. All waits are milliseconds. See [recipes](docs/recipes.md) and the [reference](docs/reference.md).

## What you can do

**Test retries without sleeping.** 🔁 Recorded calls use a virtual clock and return every wait in `RetryReport`.

```blood
let policy = neotales.retry.RetryPolicy.new(3u64, neotales.retry.Backoff.fixed(10u64))?
let report = neotales.retry.retry_call_recorded(
    policy,
    { () -> Result<str, str> => .Err("busy") },
)
assert report.attempts == 3u64
assert report.waits_ms == [10u64, 10u64]
assert report.is_err()
```

**Apply a server minimum delay.** `RetryDecision.RetryAfter` waits at least the server hint, bounded by the policy maximum wait.

```blood
let policy = neotales.retry.RetryPolicy.new(3u64, neotales.retry.Backoff.exponential(10u64, 100u64))?
let report = neotales.retry.retry_call_recorded_decided(
    policy,
    { (_error: str, attempt: u64, _delay: u64) -> neotales.retry.RetryDecision =>
        if attempt == 1u64 { neotales.retry.RetryDecision.RetryAfter { after_ms: 80u64 } }
        else { neotales.retry.RetryDecision.Retry }
    },
    { () -> Result<str, str> => .Err("busy") },
)
assert report.waits_ms == [80u64, 20u64]
```

**Cap total retries across callers.** `RetryBudget` grants retries from a token bucket or a success-ratio allowance.

## Licence

[MIT](../../LICENSE.md)
