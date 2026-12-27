# neotales.sprig

Sprig-compatible template helpers for the `neotales.gotmpl` engine: 191 registered names across strings, math, lists, dicts, encoding, regex, URLs, dates, semver, types, and the `must*` family.

[![Neotales](https://github.com/neotales/brand/raw/main/assets/logo.png)](https://github.com/neotales/blood)

[![CI](https://github.com/neotales/blood/actions/workflows/ci.yml/badge.svg?branch=dev)](https://github.com/neotales/blood/actions/workflows/ci.yml)

## Install

```sh
blood pkg add github:neotales/blood@v0.0.3 --path lib/sprig --name neotales.sprig
```

## What you can do

**Render with helpers through `gotmpl`.** 🌱 Pass `neotales.sprig.call` as the render callback. No helper reads the clock, environment, filesystem, network, or a random source on its own; environment values and time arrive through an explicit `SprigContext`.

```blood
let template = neotales.gotmpl.Template.parse("{{ .name | upper | quote }}; {{ .items | join \",\" }}")?
let data = neotales.gotmpl.Value.Map([
    ("name", neotales.gotmpl.Value.Str("acme")),
    ("items", neotales.gotmpl.Value.List([neotales.gotmpl.Value.Str("web"), neotales.gotmpl.Value.Str("api")])),
])
assert template.render_custom(data, neotales.sprig.call)? == "\"ACME\"; web,api"
```

**Call helpers directly.** 📞 Argument order follows Go templates: the piped value is the last argument.

```blood
let joined = neotales.sprig.call("join", [neotales.gotmpl.Value.Str("-"), neotales.gotmpl.Value.List([neotales.gotmpl.Value.Int(2i64), neotales.gotmpl.Value.Int(3i64)])])?
assert joined.equals(neotales.gotmpl.Value.Str("2-3"))
assert neotales.sprig.is_helper("upper")
```

**Register all helpers, or only a selected set.** 🎚️ With a selected set, unselected helpers stay unknown and a template calling one fails.

```blood
let names: Vec<str> = ["upper", "lower"]
let data = neotales.gotmpl.Value.Map([("name", neotales.gotmpl.Value.Str("acme"))])
let template = neotales.sprig.register_selected(neotales.gotmpl.Template.parse("{{ .name | upper }}")?, names.clone())
assert neotales.sprig.render_selected(template, data, names)? == "ACME"
```

See [recipes](docs/recipes.md) for context, limits, and helper families, and [reference](docs/reference.md) for the dispatch API.

## Licence

[MIT](../../LICENSE.md)
