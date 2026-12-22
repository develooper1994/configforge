# ConfigForge for .NET

The `ConfigForge` assembly (`net8.0`) builds, resolves, reads and explains
a configuration through P/Invoke over the C library's shared build
(D-172).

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
  `DefineText`, `DefineReal`, `Schema`, `SchemaFile`, `Unknown`, then `Create`,
  which spends the builder whatever happens.
- **Config:** `GetInt`, `TryGetInt`, `GetBool`, `GetText`, `GetReal`, `Has`,
  `Explain`. Use after `Dispose` throws `ObjectDisposedException`.
- **ConfigForgeException:** `Code`, `Name`, `Key`, `Source`, `Reason`, `Line`,
  `Column`, and the library's message. `Source` is the configuration source;
  it hides `Exception.Source`.

The environment is captured when `Env` is called. In the example,
`MYAPP_SERVER__PORT` supplies `server.port`; the double underscore becomes a dot.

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
