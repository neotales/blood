# neotales.sprig

Sprig-compatible template helpers for the `neotales.gotmpl` engine, covering strings, math, lists, dicts, encoding, regex, URLs, dates, semver, and the `must*` family.

[![Neotales](https://github.com/neotales/brand/raw/main/assets/logo.png)](https://github.com/neotales/blood)

[![CI](https://github.com/neotales/blood/actions/workflows/ci.yml/badge.svg?branch=dev)](https://github.com/neotales/blood/actions/workflows/ci.yml)

## Install

```sh
blood pkg add github:neotales/blood@v0.0.3 --path lib/sprig --name neotales.sprig
```

No helper reads the clock, environment, filesystem, network, or a random source on its own. Environment values and the current time arrive only through an explicit `SprigContext`.

## What you can do

**Render a template with Sprig helpers.** 🌱 Pass `neotales.sprig.call` as the render callback.

```blood
let template = neotales.gotmpl.Template.parse("{{ .name | upper | quote }}; {{ .items | join \",\" }}")?
let data = neotales.gotmpl.Value.Map([
    ("name", neotales.gotmpl.Value.Str("acme")),
    ("items", neotales.gotmpl.Value.List([neotales.gotmpl.Value.Str("web"), neotales.gotmpl.Value.Str("api")])),
])
assert template.render_custom(data, neotales.sprig.call)? == "\"ACME\"; web,api"
```

**Call helpers directly.** 📞 `call` dispatches by helper name, and `is_helper` checks registration without rendering.

```blood
let joined = neotales.sprig.call("join", [neotales.gotmpl.Value.Str("-"), neotales.gotmpl.Value.List([neotales.gotmpl.Value.Int(2i64), neotales.gotmpl.Value.Int(3i64)])])?
assert joined.equals(neotales.gotmpl.Value.Str("2-3"))

let settings = neotales.sprig.call("dict", [neotales.gotmpl.Value.Str("replicas"), neotales.gotmpl.Value.Int(3i64)])?
let replicas = neotales.sprig.call("get", [settings, neotales.gotmpl.Value.Str("replicas")])?
assert replicas.equals(neotales.gotmpl.Value.Int(3i64))
assert neotales.sprig.is_helper("upper")
```

**Register a selected helper set.** 🎚️ Unselected helpers stay unknown, so a template that calls one fails with `UnknownFunction`.

```blood
let names: Vec<str> = ["upper", "lower"]
let data = neotales.gotmpl.Value.Map([
    ("name", neotales.gotmpl.Value.Str("acme")),
])
let template = neotales.sprig.register_selected(neotales.gotmpl.Template.parse("{{ .name | upper }}")?, names.clone())
assert neotales.sprig.render_selected(template, data, names)? == "ACME"
```

**Register every helper on a template.** 📚 `func_map()` returns the full map for templates that use `with_funcs`.

```blood
let funcs = neotales.sprig.func_map()
let template = neotales.gotmpl.Template.parse("{{ .name | upper }}")?.with_funcs(funcs.clone())
let opts = neotales.gotmpl.RenderOptions.new()
let data = neotales.gotmpl.Value.Map([
    ("name", neotales.gotmpl.Value.Str("acme")),
])
assert template.render_with_funcs(data, opts, funcs, { (n: str, a: Vec<neotales.gotmpl.Value>) -> Result<neotales.gotmpl.Value, neotales.gotmpl.GotmplError> => neotales.sprig.call(n, a) })? == "ACME"
```

## Licence

[MIT](../../LICENSE.md)
