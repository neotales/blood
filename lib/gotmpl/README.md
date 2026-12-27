# neotales.gotmpl

Parses and renders Go-style templates with configurable delimiters, strict missing-key handling, render limits, and a name-based function registry.

[![Neotales](https://github.com/neotales/brand/raw/main/assets/logo.png)](https://github.com/neotales/blood)

[![CI](https://github.com/neotales/blood/actions/workflows/ci.yml/badge.svg?branch=dev)](https://github.com/neotales/blood/actions/workflows/ci.yml)

## Install

```sh
blood pkg add github:neotales/blood@v0.0.3 --path lib/gotmpl --name neotales.gotmpl
```

## What you can do

**Render a template with data.** 🧩 Parse and render errors propagate from the call.

```blood
let template = neotales.gotmpl.Template.parse("hello {{ .env.NAME }} on {{ .os }}/{{ .arch }}")?
let data = neotales.gotmpl.Value.Map([
    ("env", neotales.gotmpl.Value.Map([("NAME", neotales.gotmpl.Value.Str("acme"))])),
    ("os", neotales.gotmpl.Value.Str("linux")),
    ("arch", neotales.gotmpl.Value.Str("x86_64")),
])
assert template.render(data)? == "hello acme on linux/x86_64"
```

**Add custom functions by name, dispatch at render time.** 🔌 Blood closures cannot be stored in a struct, so `FuncMap` registers names and your dispatch closure answers them. Registered names take precedence over builtins.

```blood
let funcs = neotales.gotmpl.FuncMap.new().with("upper").with("lower")
let template = neotales.gotmpl.Template.parse("{{ .name | upper }}")?.with_funcs(funcs.clone())
let data = neotales.gotmpl.Value.Map([("name", neotales.gotmpl.Value.Str("blood"))])
let out = template.render_with_funcs(data, neotales.gotmpl.RenderOptions.new(), funcs.clone(), { (name: str, args: Vec<neotales.gotmpl.Value>) -> Result<neotales.gotmpl.Value, neotales.gotmpl.GotmplError> => neotales.sprig.call(name, args) })?
assert out == "BLOOD"
```

**Choose what a missing key does.** 🚦 The default policy is `MissingKey.Error`. Details in [recipes](docs/recipes.md) and [reference](docs/reference.md).

## Licence

[MIT](../../LICENSE.md)
