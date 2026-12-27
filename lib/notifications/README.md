# neotales.notifications

Route events to configured notification sinks with bounded retries and queueing.

[![Neotales](https://github.com/neotales/brand/raw/main/assets/logo.png)](https://github.com/neotales/blood)

[![CI](https://github.com/neotales/blood/actions/workflows/ci.yml/badge.svg?branch=dev)](https://github.com/neotales/blood/actions/workflows/ci.yml)

## Install

```sh
blood pkg add github:neotales/blood@v0.0.3 --path lib/notifications --name neotales.notifications
```

Declare the required HTTP, logging, retry, resilience, and UUID capabilities in the dependency `caps` fields.

## What you can do

- 📣 Route and deduplicate notification events.
- ⏱️ Apply sink retries and resilience controls.

## Wire the root

```blood
namespace app

provide {
    http.Client.Stub(http.ClientStubConfig.empty())
    neotales.notifications.EmailTransport.None
    std.Log.Null
    std.sys.Clock.Fixed
    std.sys.Random.Fixed
} {
    // Dispatch work here.
}
```

## Example

```blood
namespace app

test "alerts reach the memory sink" {
    let mem = neotales.notifications.MemorySink.new("audit")
    let probe = mem.shared()
    defer neotales.notifications.MemorySink.close(move probe)
    let router = neotales.notifications.AlertRouter.new()
        .with_rule(neotales.notifications.SinkRule.new(.Memory(mem)).with_min_severity(.Warn))
    defer neotales.notifications.AlertRouter.close(move router)
    provide { http.Client.Stub(http.ClientStubConfig.empty()), neotales.notifications.EmailTransport.None, std.Log.Null, std.sys.Clock.Fixed, std.sys.Random.Fixed } {
        let ev = neotales.notifications.AlertEvent.new(.Critical, "security.anomaly", "Password spray", "Elevated failures")?
            .with_source("auth-service")
            .with_dedupe_key("spray:203.0.113.0/24")
        let report = router.dispatch_now(ev, 1700000000u64)?
        assert report.delivered == 1u64
        assert probe.len() == 1u64
    }
}
```

`AlertRouter` and `MemorySink` are linear values; close them with `defer` so cleanup also runs on `?` exits. Provide already-redacted personal data in event fields and summaries. Dispatch retries are reported as waits, not slept by the synchronous router.

## Licence

Licensed under [MIT](../../LICENSE.md).
