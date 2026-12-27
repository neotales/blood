# neotales.retry

Runs retry policies with bounded backoff, injected time, and optional retry budgets.

[![Neotales](https://github.com/neotales/brand/raw/main/assets/logo.png)](https://github.com/neotales/blood)

[![CI](https://github.com/neotales/blood/actions/workflows/ci.yml/badge.svg?branch=dev)](https://github.com/neotales/blood/actions/workflows/ci.yml)

## Install

```sh
blood pkg add github:neotales/blood@v0.0.3 --path lib/retry --name neotales.retry
```

## What you can do

**Test retries without sleeping.** Recorded calls use a virtual clock and return their waits in `RetryReport`. 🔁

```blood
let policy = neotales.retry.RetryPolicy.new(3u64, neotales.retry.Backoff.fixed(10u64))?
let report = neotales.retry.retry_call_recorded(
    policy,
    { () -> Result<str, str> => .Err("busy") },
)
assert report.attempts == 3u64
assert report.waits_ms == [10u64, 10u64]
```

**Apply a server minimum delay.** `RetryAfter` is bounded by the policy's maximum wait.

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

All wait values use milliseconds. Policies do not read a clock unless the caller selects a runner that supplies one.

## Licence

[MIT](../../LICENSE.md)
