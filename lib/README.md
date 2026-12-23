# Libraries (`lib/*`)

Workspace member packages in `neotales/blood`. Every directory under `lib/` with a `package.blood` is automatically included by the root [`workspace.blood`](../workspace.blood).

## Adding a new library

```sh
blood new lib/<name> --lib
blood check
blood test
```

## Consuming from another Blood project

```sh
blood pkg add github:neotales/blood@v0.1.0 --path lib/<name>
```
