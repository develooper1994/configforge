// Start.cs - docs/start/dotnet.md: from the build to Explain (D-160).
//
//   dotnet run                         server.port = 8080, the default
//   dotnet run -- --server.port=7000   the command line overrides it

using System;
using ConfigForge;

// start:2
Builder builder = Builder.App("start").DefineInt("server.port", 8080, 1, 65535);
// end:2
// start:3
try
{
    using Config cfg = builder.Create();
    Console.WriteLine($"server.port = {cfg.GetInt("server.port")}");
    // end:3
    // start:5
    Console.Write(cfg.Explain("server.port"));
    // end:5
}
catch (ConfigForgeException e)
{
    Console.Error.WriteLine(e.Message);
    return 1;
}
return 0;
