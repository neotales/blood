# neotales.gotmpl

Parses and renders Go-style templates with a configurable function map.

[![Neotales](https://github.com/neotales/brand/raw/main/assets/logo.png)](https://github.com/neotales/blood)

[![CI](https://github.com/neotales/blood/actions/workflows/ci.yml/badge.svg?branch=dev)](https://github.com/neotales/blood/actions/workflows/ci.yml)

## Install

```sh
blood pkg add github:neotales/blood@v0.0.3 --path lib/gotmpl --name neotales.gotmpl
```

## What you can do

**Render a template with data.** Parse and render errors propagate from the call. 🧩

```blood
let template = Template.parse("hello {{ .env.NAME }} on {{ .os }}/{{ .arch }}")?
let data = Value.Map([
    ("env", Value.Map([("NAME", Value.Str("acme"))])),
    ("os", Value.Str("linux")),
    ("arch", Value.Str("x86_64")),
])
assert template.render(data)? == "hello acme on linux/x86_64"
```

**Add a custom function.** Build the function map before parsing templates.

```blood
let funcs = FuncMap.new().with("upper").with("lower")
let template = Template.parse("{{ .name | upper }}")?.with_funcs(funcs.clone())
let data = Value.Map([("name", Value.Str("blood"))])
let out = template.render_with_funcs(
    data, RenderOptions.new(), funcs.clone(),
    { (name: str, args: Vec<Value>) -> Result<Value, GotmplError> =>
        neotales.sprig.call(name, args)
    },
)?
```

## Licence

[MIT](../../LICENSE.md)
