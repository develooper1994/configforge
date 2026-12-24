# Start here: .NET

Five minutes, from the build to a value and the reason it has that value.
Everything here runs: the code is `examples/dotnet/Start.cs`.

## 1. Get it

The assembly loads the library's shared build:
`cmake -S . -B build -DBUILD_SHARED_LIBS=ON` and `cmake --build build` in a
checkout of ConfigForge, a `ProjectReference` to
`bindings/dotnet/ConfigForge/ConfigForge.csproj` in your project, and the
build's directory in `CONFIGFORGE_NATIVE_DIR`, or the library beside your
program.

Other ways in: [Guide, the .NET section](../Guide.md#net).

## 2. A contract

The key `server.port`: an integer, 8080 unless something says otherwise,
and nothing outside 1 to 65535. `Builder.App` with the program's
name reads its command line and its environment (`START_` and the key, a dot
as a double underscore).

<!-- from examples/dotnet/Start.cs start:2 -->
```csharp
Builder builder = Builder.App("start").DefineInt("server.port", 8080, 1, 65535);
```

## 3. Read a value

`Create()` is the one place anything can fail: a value out of range, a key
the contract does not have. It throws `ConfigForgeException`; after it, a
read of a key with a default cannot.

<!-- from examples/dotnet/Start.cs start:3 -->
```csharp
try
{
    using Config cfg = builder.Create();
    Console.WriteLine($"server.port = {cfg.GetInt("server.port")}");
```

Run with no arguments, it prints `server.port = 8080`.

## 4. Override it

In `examples/dotnet`, run `dotnet run -- --server.port=7000`.

The command line wins over the environment and the default;
`START_SERVER__PORT=9090` does the same from the environment, and
`--server.port=99999` is refused by `Create()`, with the range in the
message.

## 5. Ask why

<!-- from examples/dotnet/Start.cs start:5 -->
```csharp
Console.Write(cfg.Explain("server.port"));
```

The example prints the value and every source that had one:

<!-- output examples/dotnet/Start.cs -->
```text
server.port = 7000
server.port = 7000  (int)
  cli         7000                  selected   argv[1]
  default     8080                  shadowed
  env         not present
```

## 6. Where next

- [A class as the contract](../Guide.md#net): one call fills the
  program's own class or record.
- [Asking why](../Guide.md#5-asking-why): explain for every key, and what
  a report holds.
- [Errors](../Guide.md#7-errors): what the person running your program
  sees for each mistake.
