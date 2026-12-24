# ConfigForge for .NET

The `ConfigForge` assembly (`net8.0`) builds, resolves, reads and explains
a configuration through P/Invoke over the C library's shared build
(D-172).

A class or a record is a contract, and one call fills it:

```csharp
public sealed class Settings
{
    [Secret] public required string Token { get; set; }
    [Range(1, 65535)] public int Port { get; set; } = 8080;
    public TimeSpan Timeout { get; set; } = TimeSpan.FromSeconds(30);
}

Settings s = Config.Load<Settings>("myapp", args);   // --port=9000, MYAPP_PORT
```

`Config.Load`'s documentation comment says every attribute, the Guide's
".NET" the rest. With a builder and a configuration that is kept:

```csharp
using ConfigForge;

using Config cfg = new Builder()
    .DefineInt("server.port", 8080, 1, 65535)
    .File("app", Rank.UserFile, "app.toml", FileFlags.Optional)
    .Env("env", Rank.Env, "MYAPP_")
    .Create();                   // ConfigForgeException names the key and the place

long port = cfg.GetInt("server.port");
Console.WriteLine(cfg.Explain("server.port"));
```

- **Builder:** `App`, `Cli`, `Env`, `File`, `Memory`, `DefineBool`, `DefineInt`,
  `DefineText`, `DefineReal`, `Schema`, `SchemaFile`, `Define<T>`, `Unknown`, then
  `Create` or `Load<T>`, which spends the builder whatever happens.
- **Config:** `GetInt`, `TryGetInt`, `GetBool`, `GetText`, `GetReal`, `Has`,
  `Explain`, `Get<T>`, `TryGet<T>`, `Read<T>`, `Values`, `Where` and an indexer.
  Use after `Dispose` throws `ObjectDisposedException`.
- **ConfigForgeException:** `Code`, `Name`, `Key`, `Source`, `Reason`, `Line`,
  `Column`, and the library's message. `Source` is the configuration source;
  it hides `Exception.Source`.

The environment is captured when `Env` is called. In the example,
`MYAPP_SERVER__PORT` supplies `server.port`; the double underscore becomes a dot.

A `decimal` is read from the document's own digits, not through a `double`; its
range is compared as a `double`, as the contract has it.

## Microsoft.Extensions.Configuration

`ConfigForge.Extensions.Configuration` is a provider of it, an assembly of its
own so that the base has no dependency: `AddConfigForge<T>(name, args)` or
`AddConfigForge(() => new Builder()...)`, with a timed reload when asked
(`ReloadEvery`, `OnRefused`).

## Trimming

What reads a type (`Load`, `Define`, `Read`, `Get`) is marked as using
reflection, so a trimmed program is warned to keep its settings' properties;
the rest is not. `ctest -R dotnet.trim` builds both assemblies with the
trimming and AOT analyzers' warnings as errors.

## The native library

The assembly loads `configforge` from `$CONFIGFORGE_NATIVE_DIR`, then from
the application's directory, then from a package's
`runtimes/<rid>/native/`. Until the package is published (M-23-m), build
the library yourself:

```sh
cmake -S . -B build -DBUILD_SHARED_LIBS=ON
cmake --build build
CONFIGFORGE_NATIVE_DIR=$PWD/build dotnet test bindings/dotnet/ConfigForge.Tests
```

In that build, `ctest -R dotnet.test` does the same when a .NET 8 SDK is
installed.

The error's layout is read from the library's own limits, so a library
built with other `CF_KEY_MAX` or `CF_MESSAGE_MAX` works. A single-threaded
build (`CF_SINGLE_THREADED`) is refused, because .NET threads call the
library at once.
