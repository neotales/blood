# neotales.docker recipes

Examples use Blood 0.0.29 and the exported API of `neotales.docker` (package at `lib/docker/engine`). Method-style calls such as `client.ping()?` match the tests in `src/docker_tests.blood`.

## Ping, read version and info

Script the three responses in order, then inspect what was recorded.

```blood
test "ping version and info" {
    let scripted: Vec<DockerResponse> = [
        DockerResponse.text(200, "OK"),
        DockerResponse.json(200, r#"{"Version":"27.3.1","ApiVersion":"1.47","MinAPIVersion":"1.24","Os":"linux","Arch":"arm64","GitCommit":"abc","GoVersion":"1.22"}"#),
        DockerResponse.json(200, r#"{"ID":"daemon1","Containers":3,"ContainersRunning":1,"ContainersPaused":0,"ContainersStopped":2,"Images":5,"Driver":"overlay2","OperatingSystem":"Docker Desktop","Architecture":"aarch64","NCPU":8,"MemTotal":17179869184,"Name":"docker-desktop","ServerVersion":"27.3.1"}"#),
    ]
    provide { DockerTransport.Fixture(scripted) } {
        let client = DockerClient.new()
        assert client.ping()? == "OK"
        let version = client.version()?
        assert version.version == "27.3.1"
        assert version.api_version == "1.47"
        let info = client.info()?
        assert info.images == 5u64
        let recorded = DockerTransport.recorded()
        assert recorded[0u64].path == "/_ping"
        assert recorded[1u64].path == "/v1.47/version"
        assert recorded[2u64].path == "/v1.47/info"
    }
}
```

## List containers, images, volumes and networks

```blood
test "list calls" {
    let scripted: Vec<DockerResponse> = [
        DockerResponse.json(200, r#"[{"Id":"c1","Names":["/web"],"Image":"app:1","ImageID":"sha256:x","Command":"run","Created":1700000000,"State":"running","Status":"Up 2h","Ports":[{"PrivatePort":80,"PublicPort":8080,"Type":"tcp","IP":"0.0.0.0"}],"Labels":{"tier":"web"}}]"#),
        DockerResponse.json(200, r#"[{"Id":"sha256:i1","RepoTags":["app:1"],"RepoDigests":["app@sha256:d"],"Created":1700000000,"Size":1234,"VirtualSize":5678,"Labels":{}}]"#),
    ]
    provide { DockerTransport.Fixture(scripted) } {
        let client = DockerClient.new()
        let containers = client.list_containers(true)?
        assert containers[0u64].state == "running"
        assert containers[0u64].ports[0u64].public_port == 8080u64
        let images = client.list_images()?
        assert images[0u64].repo_tags == ["app:1"]
        assert DockerTransport.recorded()[0u64].path == "/v1.47/containers/json?all=1"
    }
}
```

## Create, start, stop and remove a container

```blood
pub fn lifecycle(client: DockerClient) -> str needs { DockerTransport } fails { DockerError } {
    let req = CreateContainerRequest.new("alpine:3.20")
    req.name = "demo"
    req.command = ["echo", "hi"]
    req.env = ["MODE=test"]
    req.labels = [("app", "demo")]
    req.working_dir = "/app"
    let id = client.create_container(req)?
    client.start_container(id)?
    client.stop_container(id, 5u64)?
    client.remove_container(id, RemoveContainerOptions { force: true, remove_volumes: false })?
    id
}
```

The recorded paths are `/v1.47/containers/create?name=demo`, `/v1.47/containers/<id>/start`, `/v1.47/containers/<id>/stop?t=5`, and a `DELETE` on `/v1.47/containers/<id>?force=true&v=false`.

## Inspect a container and create an exec session

```blood
pub fn inspect_and_exec(client: DockerClient) -> str needs { DockerTransport } fails { DockerError } {
    let inspected = client.inspect_container("c9")?
    assert inspected.running == true
    let exec_id = client.exec_create("c9", ExecConfig.new(["ls", "-l"]))?
    exec_id
}
```

`ExecConfig.new(["ls"]).to_json()` contains `"Cmd":["ls"]`.

## Build an image from a tar context

Pack files with `TarBuilder`, then pass the bytes to `build_image` with `BuildImageOptions`.

```blood
pub fn build(client: DockerClient) -> str needs { DockerTransport } fails { DockerError } {
    let builder = TarBuilder.new()
    builder.add_file("Dockerfile", std.bytes.of_str("FROM alpine\n"), 420u64)?
    let image_id = client.build_image(builder.finish(), BuildImageOptions.new())?
    image_id
}
```

Entry paths are validated with `is_valid_tar_entry_path(name)` and archives are bounded by `MAX_TAR_ARCHIVE_BYTES` (64 MiB default, adjustable with `TarBuilder.with_max_bytes`).

## Supply registry credentials

```blood
pub fn pull(client: DockerClient) -> () needs { DockerTransport } fails { DockerError } {
    let auth = RegistryAuth.new("alice", "s3cr3t")
    client.pull_image_with_auth("ghcr.io/example/app:1.0", .Some(auth))?
}
```

Use `auth.wipe()` when the credential is no longer needed. `encode_registry_auth(auth)` produces the encoded header value, and `redact_registry_auth(text)` scrubs secrets from log text.

## Wire a real transport at the root

```blood
// TCP daemon (needs std.sys.Net and std.sys.Clock at the root):
provide { DockerTransport.TcpTimeout("127.0.0.1:2375", 30000u64) } {
    let client = DockerClient.with_api_version("v1.47")
    client.ping()?
}

// Unix socket daemon (needs neotales.docker.UdsSys plus
// Dep { name: "neotales.docker", allow_ffi: true }):
provide { DockerTransport.Unix("/var/run/docker.sock") } {
    DockerClient.new().ping()?
}
```

On Windows the Unix transport links `c/uds_stub.c`, whose entry points report unsupported. Provide a TCP transport there instead.
