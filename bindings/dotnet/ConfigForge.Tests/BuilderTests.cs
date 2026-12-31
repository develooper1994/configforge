// The binding's five cases, the same as every binding's (M-1 step 2):
// a default, a source that beats it, a refusal at Create, Explain naming
// the winner's source, and use after Dispose.
using System;
using System.Collections.Generic;
using System.IO;
using ConfigForge;
using Xunit;

namespace ConfigForge.Tests;

public class BuilderTests
{
    private static Builder Port() =>
        new Builder().DefineInt("server.port", 8080, 1, 65535);

    [Fact]
    public void Defaults()
    {
        using Config cfg = Port().Create();
        Assert.Equal(8080, cfg.GetInt("server.port"));
        Assert.True(cfg.Has("server.port"));
        Assert.False(cfg.Has("server.host"));
    }

    [Fact]
    public void MissingIsError()
    {
        var e = Assert.Throws<ConfigForgeException>(
            () => Port().MissingIsError("server.port").Create());
        Assert.Contains("server.port", e.Message);
        using Config cfg = Port().MissingIsError().Create();
        Assert.Equal(8080, cfg.GetInt("server.port"));
    }

    [Fact]
    public void MemoryWins()
    {
        using Config cfg = Port()
            .Memory("override", Rank.UserFile,
                    new Dictionary<string, object> { ["server.port"] = 9090 })
            .Create();
        Assert.Equal(9090, cfg.GetInt("server.port"));
        Assert.True(cfg.TryGetInt("server.port", out long port));
        Assert.Equal(9090, port);
        Assert.False(cfg.TryGetInt("server.host", out _));
    }

    [Fact]
    public void EnvironmentUsesUtf8Snapshot()
    {
        string prefix = $"CFTEST_{Guid.NewGuid():N}_";
        string port = prefix + "SERVER__PORT";
        string title = prefix + "SERVER__TITLE";
        try
        {
            Environment.SetEnvironmentVariable(port, "9090");
            Environment.SetEnvironmentVariable(title, "çağrı=é");
            using Builder builder = Port().DefineText("server.title", "default")
                .Env("env", Rank.Env, prefix);
            Environment.SetEnvironmentVariable(port, "9091");
            Environment.SetEnvironmentVariable(title, null);
            using Config cfg = builder.Create();
            Assert.Equal(9090, cfg.GetInt("server.port"));
            Assert.Equal("çağrı=é", cfg.GetText("server.title"));
        }
        finally
        {
            Environment.SetEnvironmentVariable(port, null);
            Environment.SetEnvironmentVariable(title, null);
        }
    }

    [Fact]
    public void EnvNameGivesTheKey()
    {
        string chosen = $"CFTEST_{Guid.NewGuid():N}_PORT";
        try
        {
            Environment.SetEnvironmentVariable(chosen, "9092");
            using Config cfg = Port().EnvName("server.port", chosen)
                .Env("env", Rank.Env, "CFTEST_NONE_").Create();
            Assert.Equal(9092, cfg.GetInt("server.port"));
        }
        finally
        {
            Environment.SetEnvironmentVariable(chosen, null);
        }
        _ = Assert.Throws<ConfigForgeException>(
            () => Port().EnvName("server.prot", "PORT").Create());
    }

    [Fact]
    public void RangeRefused()
    {
        Builder b = Port().Memory(
            "m", Rank.UserFile, new Dictionary<string, object> { ["server.port"] = 70000 });
        ConfigForgeException e = Assert.Throws<ConfigForgeException>(() => b.Create());
        // What the Python binding reads for the same input.
        Assert.Equal("validate", e.Name);
        Assert.Equal("server.port", e.Key);
        Assert.Equal("server.port: 70000 is outside 1..65535", e.Message);
        Assert.NotEqual(0, e.Code);
    }

    [Fact]
    public void NamesMadeIntoKeys()
    {
        string path = $"cf-{Guid.NewGuid():N}.json";
        File.WriteAllText(path, "{\"creation date\": \"a\"}");
        try
        {
            using Config c = new Builder().File("f", Rank.UserFile, path, FileFlags.FoldNames).Create();
            Assert.Equal("a", c.GetText("creation_date"));
            Assert.Throws<ConfigForgeException>(
                () => new Builder().File("f", Rank.UserFile, path, FileFlags.CompressedGzip).Create());
        }
        finally
        {
            File.Delete(path);
        }
    }

    // Not one of the five: the members after the inline store (line,
    // column, reason) are where the layout read from the library's limits
    // could go wrong, and a parse error is the one that fills them.
    [Fact]
    public void PlaceOfAParseError()
    {
        // In the working directory: a source past the library's limit, as a
        // path under the temporary directory can be, is cut in the error.
        string path = $"cf-{Guid.NewGuid():N}.json";
        File.WriteAllText(path, "{\n  \"a\": 1,\n  \"b\": }\n");
        try
        {
            Builder b = new Builder().File("f", Rank.UserFile, path);
            ConfigForgeException e = Assert.Throws<ConfigForgeException>(() => b.Create());
            Assert.Equal("source", e.Name);
            Assert.Equal(path, e.Source);
            Assert.Equal(3, e.Line);
            Assert.Equal(8, e.Column);
            Assert.Equal("syntax", e.Reason);
            Assert.StartsWith(path + ":3:8: ", e.Message, StringComparison.Ordinal);
        }
        finally
        {
            File.Delete(path);
        }
    }

    [Fact]
    public void Explain()
    {
        using Config cfg = Port()
            .Memory("override", Rank.UserFile,
                    new Dictionary<string, object> { ["server.port"] = 9090 })
            .Create();
        string text = cfg.Explain("server.port");
        Assert.Contains("override", text, StringComparison.Ordinal);
        Assert.Contains("9090", text, StringComparison.Ordinal);
    }

    // The command line is this process's, or a given one with the program's name first.
    [Fact]
    public void AppReadsACommandLine()
    {
        using Config given = Builder.App("app", ["app", "--server.port=7000"])
            .DefineInt("server.port", 8080, 1, 65535).Create();
        Assert.Equal(7000, given.GetInt("server.port"));
        using Config own = Builder.App("app").DefineInt("server.port", 8080, 1, 65535).Create();
        Assert.Equal(8080, own.GetInt("server.port"));
    }

    // A C text ends at its first NUL: such a text is refused, not cut.
    [Fact]
    public void NulRefused()
    {
        Assert.Throws<ArgumentException>(() => Port().DefineText("title", "abc\0def"));
        Assert.Throws<ArgumentException>(() => Port().Memory(
            "m", Rank.UserFile, new Dictionary<string, object> { ["title"] = "abc\0def" }));
        Assert.Throws<ArgumentException>(() => Port().Memory(
            "m", Rank.UserFile, new Dictionary<string, object> { ["title\0x"] = "abc" }));
        Assert.Throws<ArgumentException>(() => Builder.App("app", new[] { "app", "--a=b\0c" }));
        using Config cfg = Port().Create();
        Assert.Throws<ArgumentException>(() => cfg.GetInt("server.port\0x"));
    }

    [Fact]
    public void RealStaysReal()
    {
        using Config cfg = new Builder()
            .Memory("m", Rank.UserFile, new Dictionary<string, object> { ["gain"] = 1.0 })
            .Create();
        Assert.False(cfg.TryGetInt("gain", out _));
        try
        {
            Assert.Equal(1.0, cfg.GetReal("gain"));
        }
        catch (NotSupportedException)
        {
            // A library built without reals (CF_WITH_REAL) says so.
        }
    }

    [Fact]
    public void Disposed()
    {
        Config cfg = Port().Create();
        cfg.Dispose();
        Assert.Throws<ObjectDisposedException>(() => cfg.GetInt("server.port"));
        cfg.Dispose(); // a second Dispose does nothing
    }
}
