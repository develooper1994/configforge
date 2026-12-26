// Config.Load<T> (Y-55, D-256): each type a property can have, what is refused and
// in which words, a class and a record, and Get<T> for one value.
using System;
using System.Collections.Generic;
using System.ComponentModel;
using System.ComponentModel.DataAnnotations;
using System.IO;
using System.Net;
using ConfigForge;
using Xunit;

namespace ConfigForge.Tests;

public class SettingsTests
{
    public enum Level
    {
        Debug,
        Info,
        VeryLoud,
    }

    public sealed class Server
    {
        public string Host { get; set; } = "0.0.0.0";

        [Range(1, 65535), Restart, Description("Where to listen")]
        public ushort Port { get; set; } = 8080;

        [Range(typeof(TimeSpan), "00:00:01", "01:00:00")]
        public TimeSpan Timeout { get; init; } = TimeSpan.FromSeconds(30);
    }

    public sealed class Settings
    {
        [Secret]
        public required string Token { get; set; }
        public Server Server { get; set; } = new() { Host = "outer" };
        public Level LogLevel { get; set; } = Level.Info;
        [Range(1, 64)]
        public int? Workers { get; set; }
        public Uri Home { get; set; } = new("http://localhost/");
        public IPAddress? Peer { get; set; }
        public List<int> Ports { get; set; } = [80, 443];
        public IReadOnlyList<string> Tags { get; set; } = [];
        [AllowedValues("r", "w"), ConfigKey("open")]
        public string Mode { get; set; } = "r";
        public bool Verbose { get; set; }
        [Range(0.0, 1.0)]
        public double Rate { get; set; } = 0.5;
        [StringLength(4)]
        public string? Short { get; set; }
        public int Computed => 3;
    }

    public sealed record Limits(int Rows, string Name = "n", Level Level = Level.Debug, double? Share = null)
    {
        public int Extra { get; init; } = 9;
    }

    public sealed record Nested(Limits Limits, [property: ConfigKey("on")] bool Enabled = true);

    private static Builder With(params (string, object)[] values)
    {
        var all = new Dictionary<string, object>();
        foreach ((string key, object value) in values)
        {
            all[key] = value;
        }
        return new Builder().Memory("file", Rank.UserFile, all).Unknown(UnknownPolicy.Reject);
    }

    [Fact]
    public void Defaults()
    {
        Settings s = With(("token", "t")).Load<Settings>();
        Assert.Equal("t", s.Token);
        Assert.Equal("outer", s.Server.Host);
        Assert.Equal(8080, s.Server.Port);
        Assert.Equal(TimeSpan.FromSeconds(30), s.Server.Timeout);
        Assert.Equal(Level.Info, s.LogLevel);
        Assert.Null(s.Workers);
        Assert.Equal("http://localhost/", s.Home.ToString());
        Assert.Null(s.Peer);
        Assert.Equal(new[] { 80, 443 }, s.Ports);
        Assert.Empty(s.Tags);
        Assert.Equal("r", s.Mode);
        Assert.False(s.Verbose);
        Assert.Equal(0.5, s.Rate);
        Assert.Null(s.Short);
    }

    [Fact]
    public void Values()
    {
        Settings s = With(("token", "t"), ("server.port", 9), ("server.timeout", "1m30s"),
                          ("log_level", "very_loud"), ("workers", 3), ("home", "http://h/"),
                          ("peer", "::1"), ("ports.count", 1), ("ports.0", 7), ("tags.count", 2),
                          ("tags.0", "a"), ("tags.1", "b"), ("open", "w"), ("verbose", true),
                          ("rate", 0.25), ("short", "abcd")).Load<Settings>();
        Assert.Equal(9, s.Server.Port);
        Assert.Equal(TimeSpan.FromSeconds(90), s.Server.Timeout);
        Assert.Equal(Level.VeryLoud, s.LogLevel);
        Assert.Equal(3, s.Workers);
        Assert.Equal("h", s.Home.Host);
        Assert.Equal(IPAddress.IPv6Loopback, s.Peer);
        Assert.Equal(new[] { 7 }, s.Ports);
        Assert.Equal(new[] { "a", "b" }, s.Tags);
        Assert.Equal("w", s.Mode);
        Assert.True(s.Verbose);
        Assert.Equal(0.25, s.Rate);
        Assert.Equal("abcd", s.Short);
    }

    [Theory]
    [InlineData("server.port", 0, "1..65535")]
    [InlineData("server.port", 65536, "1..65535")]
    [InlineData("server.timeout", "2h", "outside")]
    [InlineData("log_level", "loud", "very_loud")]
    [InlineData("workers", 65, "1..64")]
    [InlineData("peer", "nowhere", "file: peer: ")]
    [InlineData("open", "x", "open")]
    [InlineData("rate", 1.5, "outside")]
    [InlineData("short", "abcde", "short")]
    [InlineData("nope", 1, "nope")]
    public void Refusals(string key, object value, string says)
    {
        ConfigForgeException e = Assert.Throws<ConfigForgeException>(
            () => With(("token", "t"), (key, value)).Load<Settings>());
        Assert.Equal(key, e.Key);
        Assert.Contains(says, e.Message, StringComparison.Ordinal);
    }

    [Fact]
    public void RequiredIsMissing()
    {
        ConfigForgeException e = Assert.Throws<ConfigForgeException>(() => With().Load<Settings>());
        Assert.Equal("required", e.Name);
        Assert.Equal("token", e.Key);
        e = Assert.Throws<ConfigForgeException>(() => With().Load<Nested>());
        Assert.Equal("limits.rows", e.Key);
    }

    [Fact]
    public void Records()
    {
        Nested n = With(("limits.rows", 5), ("limits.level", "info"), ("on", false)).Load<Nested>();
        Assert.Equal(new Nested(new Limits(5, "n", Level.Info), false), n);
        n = With(("limits.rows", 5), ("limits.extra", 1), ("limits.share", 0.5)).Load<Nested>();
        Assert.Equal(1, n.Limits.Extra);
        Assert.Equal(0.5, n.Limits.Share);
    }

    private sealed class Hidden
    {
        [Secret]
        public required IPAddress Peer { get; set; }
    }

    public sealed class Formats
    {
        [Format(TextFormat.Uri)] public string Url { get; set; } = "https://example.org/";
        [Format(TextFormat.IPv4)] public List<string> Peers { get; set; } = [];
    }

    public sealed class NoText
    {
        [Format(TextFormat.Uri)] public int Number { get; set; } = 1;
    }

    [Fact]
    public void AFormat()
    {
        Formats s = With(("peers.count", 1), ("peers.0", "10.0.0.1")).Load<Formats>();
        Assert.Equal(new[] { "10.0.0.1" }, s.Peers);
        ConfigForgeException e = Assert.Throws<ConfigForgeException>(
            () => With(("url", "example.org")).Load<Formats>());
        Assert.Contains("not in the format uri", e.Message, StringComparison.Ordinal);
        _ = Assert.Throws<ConfigForgeException>(
            () => With(("peers.count", 1), ("peers.0", "here")).Load<Formats>());
        _ = Assert.Throws<ArgumentException>(() => With().Load<NoText>());
    }

    public sealed class Steps
    {
        [Step(512)] public int Block { get; set; } = 4096;
        [Step(8), Unique] public List<int> Sizes { get; set; } = [];
    }

    public sealed class NoStep
    {
        [Step(2)] public string Text { get; set; } = "";
    }

    [Theory]
    [InlineData(1024, 16, null)]
    [InlineData(1000, 16, "not a multiple of 512")]
    [InlineData(1024, 12, "not a multiple of 8")]
    [InlineData(1024, 8, "'sizes.1' has the value of 'sizes.0'")]
    public void AStepAndNoValueTwice(int block, int last, string? says)
    {
        Builder b = With(("block", block), ("sizes.count", 2), ("sizes.0", 8), ("sizes.1", last));
        if (says is null)
        {
            Assert.Equal(new[] { 8, last }, b.Load<Steps>().Sizes);
            return;
        }
        ConfigForgeException e = Assert.Throws<ConfigForgeException>(() => b.Load<Steps>());
        Assert.Contains(says, e.Message, StringComparison.Ordinal);
        _ = Assert.Throws<ArgumentException>(() => With().Load<NoStep>());
    }

    [Fact]
    public void ASecretIsNotShown()
    {
        ConfigForgeException e = Assert.Throws<ConfigForgeException>(
            () => With(("peer", "hunter2")).Load<Hidden>());
        Assert.DoesNotContain("hunter2", e.Message, StringComparison.Ordinal);
        using Config cfg = With(("token", "hunter2")).Define<Settings>().Create();
        Assert.DoesNotContain("hunter2", cfg.Explain("token"), StringComparison.Ordinal);
        Assert.Equal("hunter2", cfg.Read<Settings>().Token);
    }

    [Fact]
    public void ThePlace()
    {
        string path = $"cf-{Guid.NewGuid():N}.json";
        File.WriteAllText(path, "{\n  \"token\": \"t\",\n  \"peer\": \"nowhere\"\n}\n");
        try
        {
            ConfigForgeException e = Assert.Throws<ConfigForgeException>(
                () => new Builder().File("f", Rank.UserFile, path).Load<Settings>());
            Assert.StartsWith(path + ":3:", e.Message, StringComparison.Ordinal);
        }
        finally
        {
            File.Delete(path);
        }
    }

    private sealed class Wide
    {
        [Range(0, 256)]
        public byte N { get; set; } = 1;
    }

    private sealed class Fine
    {
        public TimeSpan T { get; set; } = TimeSpan.FromTicks(1);
    }

    private sealed class Odd
    {
        public Dictionary<int, int> M { get; set; } = [];
    }

    private sealed class Loop
    {
        public Loop? Next { get; set; }
    }

    private sealed class Outside
    {
        [Range(1, 9)]
        public int N { get; set; }
    }

    [Fact]
    public void WhatIsNoContract()
    {
        Assert.Contains("wider", Assert.Throws<ArgumentException>(() => new Builder().Load<Wide>()).Message, StringComparison.Ordinal);
        Assert.Contains("milliseconds", Assert.Throws<ArgumentException>(() => new Builder().Load<Fine>()).Message, StringComparison.Ordinal);
        Assert.Contains("Parse(string)", Assert.Throws<ArgumentException>(() => new Builder().Load<Odd>()).Message, StringComparison.Ordinal);
        Assert.Contains("inside itself", Assert.Throws<ArgumentException>(() => new Builder().Load<Loop>()).Message, StringComparison.Ordinal);
        Assert.Equal("definition", Assert.Throws<ConfigForgeException>(() => new Builder().Load<Outside>()).Name);
    }

    public sealed record Path(string Name, [property: Range(1, 100)] int Max = 10);

    public sealed class Upstream
    {
        public required string Host { get; set; }
        [Range(1, 65535)]
        public ushort Port { get; set; } = 80;
        public List<string> Tags { get; set; } = ["x"];
        public IReadOnlyList<Path> Paths { get; set; } = [];
        [Secret]
        public string? Key { get; set; }
        public Server Admin { get; set; } = new();
    }

    public sealed class Balancer
    {
        [MinLength(1), MaxLength(2), Description("The servers")]
        public required List<Upstream> Upstream { get; set; }
        public Path[]? Spare { get; set; }
        public List<Path> Other { get; set; } = [];
    }

    private sealed class Full
    {
        public List<Path> Up { get; set; } = [new Path("/")];
    }

    public sealed class Site
    {
        public required string Host { get; set; }
        public ushort Port { get; set; } = 80;
        public List<Path> Paths { get; set; } = [];
        public Dictionary<string, int> Limit { get; set; } = [];
        [Secret]
        public string? Key { get; set; }
    }

    public sealed class Fleet
    {
        public Dictionary<string, Site> Server { get; set; } = [];
        [Range(1, 9)]
        public IReadOnlyDictionary<string, byte> Labels { get; set; } = new Dictionary<string, byte>();
        public SortedDictionary<string, Path>? Far { get; set; }
        [Secret]
        public IDictionary<string, Level>? Levels { get; set; }
    }

    public sealed record ByName(Dictionary<string, Path> Each);

    private sealed class Knot
    {
        public Dictionary<string, Knot> Each { get; set; } = [];
    }

    private sealed class Filled
    {
        public Dictionary<string, int> Each { get; set; } = new() { ["a"] = 1 };
    }

    private sealed class Lists
    {
        public Dictionary<string, List<int>> Each { get; set; } = [];
    }

    private sealed class Numbered
    {
        public Dictionary<int, int> Each { get; set; } = [];
    }

    private sealed record Job(
        [Argument] string Source,
        [Alias("v"), Counted] int Verbose = 0,
        [Alias("p"), Alias("listen")] int Port = 80);

    [Fact]
    public void TheCommandLine()
    {
        Job Run(params string[] args)
        {
            using Config cfg = new Builder().Define<Job>().Cli("cli", Rank.Cli, ["prog", .. args]).Create();
            return cfg.Read<Job>();
        }
        Assert.Equal(new Job("a", 3, 8080), Run("-vvp8080", "a", "-v"));
        Assert.Equal(new Job("-a", 0, 9), Run("--listen", "9", "--", "-a"));
        Assert.Contains("one argument too many",
                        Assert.Throws<ConfigForgeException>(() => Run("a", "b")).Message);
        _ = Assert.Throws<ConfigForgeException>(() => Run());
    }

    private enum Verb
    {
        Serve,
        Build,
    }

    private sealed record Tool([Command] Verb Command, bool Verbose = false);

    private sealed record Serve([Argument] string Root, [Alias("p")] int Port = 80);

    private sealed record Build([Alias("p")] string Path = "out");

    [Fact]
    public void CommandsHaveTheirKeys()
    {
        Config Run(params string[] args) =>
            new Builder().Define<Tool>().Define<Serve>("serve").Define<Build>("build")
                .Cli("cli", Rank.Cli, ["prog", .. args]).Create();
        using Config one = Run("serve", "-p", "81", "www");
        Assert.Equal(Verb.Serve, one.Read<Tool>().Command);
        Assert.Equal(new Serve("www", 81), one.Read<Serve>("serve"));
        using Config two = Run("build", "--path=x", "--verbose");
        Assert.True(two.Read<Tool>().Verbose);
        Assert.Equal(new Build("x"), two.Read<Build>("build"));
        _ = Assert.Throws<ConfigForgeException>(() => Run("serve"));
    }

    private sealed record Inner(int Port = 80);

    private sealed class Told
    {
        [Description("Where it listens")]
        public Inner Server { get; set; } = new();

        [Description("Each by its name")]
        public Dictionary<string, Inner> Peers { get; set; } = [];

        [Hidden]
        public bool Dump { get; set; }
    }

    [Fact]
    public void TheUsageHasTheSections()
    {
        using Config cfg = new Builder().Define<Told>().Create();
        string text = cfg.Usage("tool", "TOOL_");
        Assert.StartsWith("Usage: tool [options]\n", text, StringComparison.Ordinal);
        Assert.Contains("\n[server] Where it listens\n  --server.port <int>\n", text, StringComparison.Ordinal);
        Assert.Contains("\n[peers] Each by its name\n", text, StringComparison.Ordinal);
        Assert.Contains("env TOOL_SERVER_PORT", text, StringComparison.Ordinal);
        Assert.DoesNotContain("dump", text, StringComparison.Ordinal);
        using Config two = new Builder().DefineInt("a.n", 1).Describe("a", "One").Create();
        Assert.Contains("[a] One", two.Usage("t"), StringComparison.Ordinal);
    }

    private sealed record Spare(int N, int? Port, string? Host, List<int>? Tags, List<Inner>? Peers, int? Set = 5);

    [Fact]
    public void ANullIsAbsent()
    {
        string path = System.IO.Path.GetTempFileName() + ".json";
        try
        {
            System.IO.File.WriteAllText(path,
                "{\"n\":1,\"port\":null,\"host\":null,\"tags\":null,\"peers\":null,\"set\":null}");
            using Config cfg = new Builder().File("f", Rank.UserFile, path).Define<Spare>().Create();
            Assert.Equal(new Spare(1, null, null, null, null), cfg.Read<Spare>());
            System.IO.File.WriteAllText(path, "{\"n\":null}");
            var e = Assert.Throws<ConfigForgeException>(
                () => new Builder().File("f", Rank.UserFile, path).Define<Spare>().Create());
            Assert.Contains("null where int", e.Message, StringComparison.Ordinal);
        }
        finally
        {
            System.IO.File.Delete(path);
        }
    }

    private sealed record Places([FileRelative] string Data, [FileRelative] string None = "here");

    [Fact]
    public void APathRelativeToItsFile()
    {
        string path = System.IO.Path.GetTempFileName() + ".toml";
        System.IO.File.WriteAllText(path, "Data = \"x\"\n".ToLowerInvariant());
        try
        {
            using Config cfg = new Builder().File("f", Rank.UserFile, path)
                .Define<Places>().Create();
            string front = path[..(path.LastIndexOfAny(['/', '\\']) + 1)];
            Assert.Equal(new Places(front + "x"), cfg.Read<Places>());
        }
        finally
        {
            System.IO.File.Delete(path);
        }
    }

    [Fact]
    public void APartOfAFile()
    {
        string path = System.IO.Path.GetTempFileName();
        System.IO.File.WriteAllText(path, "[tool.Other]\nA = 1\n[tool.app]\nname = \"x\"\n");
        try
        {
            using Config cfg = new Builder().FilePart("f", Rank.UserFile, path, "tool.app", "c")
                .Define<Path>("c").Create();
            Assert.Equal(new Path("x"), cfg.Read<Path>("c"));
            Assert.Throws<ConfigForgeException>(
                () => new Builder().FilePart("f", Rank.UserFile, path, "tool.app.name").Create());
        }
        finally
        {
            System.IO.File.Delete(path);
        }
    }

    [Fact]
    public void UnderAKey()
    {
        using Config cfg = With(("cache.a.name", "x"), ("cache.b.name", "y"), ("cache.b.max", "3"))
            .Define<Path>("cache.a").Define<Path>("cache.b").Unknown(UnknownPolicy.Reject).Create();
        Assert.Equal((new Path("x"), new Path("y", 3)), (cfg.Read<Path>("cache.a"), cfg.Read<Path>("cache.b")));
        Assert.Equal("c.name",
            Assert.Throws<ConfigForgeException>(() => new Builder().Define<Path>("c").Create()).Key);
    }

    [Fact]
    public void NamesThatTheUserPicks()
    {
        Fleet f = From<Fleet>("""
            {"server": {"beta": {"host": "b", "paths": [{"name": "/"}]},
                        "alpha": {"host": "a", "port": 9, "limit": {"ann": 3}}},
             "labels": {"one": 1}, "far": {"y": {"name": "n"}, "x": {"name": "m", "max": 3}}}
            """);
        Assert.Equal((string[])["alpha", "beta"], f.Server.Keys);
        Assert.Equal(("a", (ushort)9, 3), (f.Server["alpha"].Host, f.Server["alpha"].Port, f.Server["alpha"].Limit["ann"]));
        Assert.Equal((ushort)80, f.Server["beta"].Port);
        Assert.Equal([new Path("/")], f.Server["beta"].Paths);
        Assert.Empty(f.Server["beta"].Limit);
        Assert.Equal((byte)1, f.Labels["one"]);
        Assert.Equal((Path[])[new Path("m", 3), new Path("n")], f.Far!.Values);
        Assert.Null(f.Levels);

        Assert.Empty(new Builder().Load<Fleet>().Server);
        Assert.Empty(new Builder().Load<ByName>().Each);
        Assert.Equal(new Path("p"), From<ByName>("""{"each": {"a": {"name": "p"}}}""").Each["a"]);
    }

    [Theory]
    [InlineData("""{"server": {"a": {"port": 1}}}""", "server.a.host")]
    [InlineData("""{"server": {"a": {"host": "a", "port": 65536}}}""", "server.a.port")]
    [InlineData("""{"server": {"a": {"host": "a", "hots": 1}}}""", "server.a.hots")]
    [InlineData("""{"labels": {"a": 10}}""", "labels.a")]
    [InlineData("""{"levels": {"a": "hunter2"}}""", "levels.a")]
    public void NamesThatAreRefused(string text, string key)
    {
        ConfigForgeException e = Assert.Throws<ConfigForgeException>(() => From<Fleet>(text));
        Assert.Equal(key, e.Key);
        Assert.DoesNotContain("hunter2", e.Message, StringComparison.Ordinal);
    }

    [Fact]
    public void WhatIsNoMap()
    {
        static string Why<T>() where T : notnull => Assert.Throws<ArgumentException>(() => new Builder().Load<T>()).Message;
        Assert.Contains("inside itself", Why<Knot>(), StringComparison.Ordinal);
        Assert.Contains("is empty", Why<Filled>(), StringComparison.Ordinal);
        Assert.Contains("no lists", Why<Lists>(), StringComparison.Ordinal);
        Assert.Contains("each: no configuration value", Why<Numbered>(), StringComparison.Ordinal);
    }

    private static Balancer Balance(string text) => From<Balancer>(text);

    private static T From<T>(string text) where T : notnull
    {
        string file = System.IO.Path.GetTempFileName();
        try
        {
            File.WriteAllText(file + ".json", text);
            return new Builder().File("file", Rank.UserFile, file + ".json").Unknown(UnknownPolicy.Reject).Load<T>();
        }
        finally
        {
            File.Delete(file);
            File.Delete(file + ".json");
        }
    }

    [Fact]
    public void ListsOfTables()
    {
        Balancer b = Balance("""
            {"upstream": [{"host": "a", "tags": ["p", "q"], "key": "k", "admin": {"port": 7},
                           "paths": [{"name": "/"}, {"name": "/x", "max": 3}]},
                          {"host": "b", "port": 9}]}
            """);
        Assert.Equal(2, b.Upstream.Count);
        Upstream a = b.Upstream[0];
        Assert.Equal(("a", (ushort)80, "k", (ushort)7, "0.0.0.0"), (a.Host, a.Port, a.Key, a.Admin.Port, a.Admin.Host));
        Assert.Equal(["p", "q"], a.Tags);
        Assert.Equal([new Path("/"), new Path("/x", 3)], a.Paths);
        Assert.Equal(("b", (ushort)9), (b.Upstream[1].Host, b.Upstream[1].Port));
        Assert.Equal(["x"], b.Upstream[1].Tags);
        Assert.Empty(b.Upstream[1].Paths);
        Assert.Null(b.Spare);
        Assert.Empty(b.Other);
    }

    [Theory]
    [InlineData("""{"upstream": [{"host": "a"}, {}]}""", "upstream.1.host")]
    [InlineData("""{"upstream": [{"host": "a", "port": 0}]}""", "upstream.0.port")]
    [InlineData("""{"upstream": [{"host": "a", "paths": [{"name": "", "max": 101}]}]}""", "upstream.0.paths.0.max")]
    [InlineData("""{"upstream": [{"host": "a", "hots": 1}]}""", "upstream.0.hots")]
    [InlineData("""{"upstream": []}""", "upstream.count")]
    [InlineData("{}", "upstream.count")]
    public void TablesThatAreRefused(string text, string key) =>
        Assert.Equal(key, Assert.Throws<ConfigForgeException>(() => Balance(text)).Key);

    [Fact]
    public void TablesHaveNoDefault() =>
        Assert.Contains("empty", Assert.Throws<ArgumentException>(() => new Builder().Load<Full>()).Message, StringComparison.Ordinal);

    public sealed class Own
    {
        public static Own Parse(string s) => throw new FormatException($"no Own is '{s}'");
    }

    [Fact]
    public void ASecretIsNotShownByGet()
    {
        using Config cfg = With(("token", "hunter2")).Define<Settings>().Create();
        foreach (Action read in new Action[] { () => cfg.Get<Own>("token"), () => cfg.Get<Level>("token") })
        {
            Assert.DoesNotContain("hunter2", Assert.Throws<ConfigForgeException>(read).Message, StringComparison.Ordinal);
        }
        // In a table of a list too, whose definition is of every table's member.
        using Config many = new Builder().Memory("m", Rank.UserFile, new Dictionary<string, object>
        {
            ["upstream.0.host"] = "h",
            ["upstream.0.key"] = "hunter2",
            ["upstream.count"] = 1,
        }).Define<Balancer>().Create();
        Assert.DoesNotContain("hunter2",
            Assert.Throws<ConfigForgeException>(() => many.Get<Own>("upstream.0.key")).Message, StringComparison.Ordinal);
    }

    private sealed class MarkedSection
    {
        [Secret]
        public Server Server { get; set; } = new();
    }

    private sealed class MarkedTables
    {
        [Secret]
        public List<Path> Up { get; set; } = [];
    }

    [Fact]
    public void AMarkIsOfAProperty()
    {
        Assert.Contains("server: ", Assert.Throws<ArgumentException>(() => new Builder().Load<MarkedSection>()).Message, StringComparison.Ordinal);
        Assert.Contains("up: ", Assert.Throws<ArgumentException>(() => new Builder().Load<MarkedTables>()).Message, StringComparison.Ordinal);
    }

    public readonly record struct Spot(string Host = "h", ushort Port = 8080);

    public sealed class Spots
    {
        public List<Spot> S { get; set; } = [];
    }

    [Fact]
    public void ARecordStructHasItsDefaults()
    {
        Spots s = With(("s.count", 2), ("s.0.host", "a"), ("s.1.port", 1)).Load<Spots>();
        Assert.Equal([new Spot("a", 8080), new Spot("h", 1)], s.S);
    }

    public sealed class Money
    {
        public decimal D { get; set; } = 99999999999999.99m;
        public List<decimal> L { get; set; } = [0.1234567890123456789m];
    }

    [Fact]
    public void ADecimalIsExact()
    {
        Money m = new Builder().Load<Money>();
        Assert.Equal((99999999999999.99m, 0.1234567890123456789m), (m.D, m.L[0]));
        string file = $"cf-{Guid.NewGuid():N}.json";
        try
        {
            File.WriteAllText(file, """{"d": 0.1234567890123456789, "l": [99999999999999.99, 1e-3, 5.0]}""");
            m = new Builder().File("f", Rank.UserFile, file).Load<Money>();
            Assert.Equal(0.1234567890123456789m, m.D);
            Assert.Equal([99999999999999.99m, 0.001m, 5.0m], m.L);
        }
        finally
        {
            File.Delete(file);
        }
    }

    [Fact]
    public void AMissingMemberIsNamedWithItsTable()
    {
        using Config cfg = With(("s.count", 2), ("s.0.name", "a"), ("s.1.max", 1)).Unknown(UnknownPolicy.Ignore).Create();
        Assert.Equal("s.1.name", Assert.Throws<ConfigForgeException>(() => cfg.Read<Named>()).Key);
    }

    public sealed class Named
    {
        public List<Path> S { get; set; } = [];
    }

    public sealed record Beside(string Mode = "x")
    {
        public int Port { get; init; } = 80;
        public int? Limit { get; init; } = 7;
        public string? Note { get; init; } = "n";
        public List<int> Few { get; init; } = [1];
    }

    // A property beside a constructor's parameters stays as constructed without its
    // key or with a null, and takes that null only where its type may be null.
    [Fact]
    public void ANullBesideParameters()
    {
        Beside plain = new Builder().Load<Beside>();
        Assert.Equal((80, 7, "n", 1), (plain.Port, plain.Limit, plain.Note, plain.Few.Count));
        string file = $"cf-{Guid.NewGuid():N}.json";
        try
        {
            File.WriteAllText(file, """{"limit": null, "note": null}""");
            Beside none = new Builder().File("f", Rank.UserFile, file).Load<Beside>();
            Assert.Equal((80, 7, "n"), (none.Port, none.Limit, none.Note));
            foreach (string key in (string[])["port", "few"])
            {
                File.WriteAllText(file, $$"""{"{{key}}": null}""");
                Assert.Equal(key, Assert.Throws<ConfigForgeException>(
                    () => new Builder().File("f", Rank.UserFile, file).Load<Beside>()).Key);
            }
        }
        finally
        {
            File.Delete(file);
        }
    }

    public sealed class Peer
    {
        public int Port { get; set; } = 80;

        public List<string> Tags { get; set; } = [];

        public Dictionary<string, int> Limits { get; set; } = [];
    }

    public sealed class House
    {
        public string Name { get; set; } = "n";

        public Peer? Home { get; set; }
    }

    // A section that is null is written as no key of it.
    [Fact]
    public void ANullSectionGoes()
    {
        string file = $"cf-{Guid.NewGuid():N}.json";
        try
        {
            File.WriteAllText(file, """{"name": "x", "home": {"port": 1, "tags": ["a"], "limits": {"l": 2}}}""");
            using (Config cfg = new Builder().Overrides("user", Rank.UserFile, file).Define<House>().Create())
            {
                House h = cfg.Read<House>();
                Assert.Equal((1, 1, 2), (h.Home!.Port, h.Home.Tags.Count, h.Home.Limits["l"]));
                h.Home = null;
                using Edit e = cfg.Edit("user");
                e.Put(h).Commit();
            }
            string text = File.ReadAllText(file);
            Assert.DoesNotContain("port", text, StringComparison.Ordinal);
            Assert.DoesNotContain("tags", text, StringComparison.Ordinal);
            Assert.DoesNotContain("limits", text, StringComparison.Ordinal);
            Assert.Contains("\"x\"", text, StringComparison.Ordinal);
        }
        finally
        {
            File.Delete(file);
        }
    }

    [Fact]
    public void OneCall()
    {
        Settings s = Config.Load<Settings>("cfload", ["--token=x", "--server.port=7070"]);
        Assert.Equal(7070, s.Server.Port);
        Assert.Throws<ConfigForgeException>(() => Config.Load<Settings>("cfload", ["--token=x", "--nope=1"]));
    }

    [Fact]
    public void OneValue()
    {
        using Config cfg = With(("n", 300), ("r", 1.5), ("b", true), ("s", "::1"), ("l.count", 2),
                                ("l.0", "a"), ("l.1", "b")).Unknown(UnknownPolicy.Ignore).Create();
        Assert.Equal(300, cfg.Get<int>("n"));
        Assert.Equal(TimeSpan.FromMilliseconds(300), cfg.Get<TimeSpan>("n"));
        Assert.Equal(1.5f, cfg.Get<float>("r"));
        Assert.Equal(IPAddress.IPv6Loopback, cfg.Get<IPAddress>("s"));
        Assert.Equal(new[] { "a", "b" }, cfg.Get<string[]>("l"));
        Assert.False(cfg.TryGet<sbyte>("n", out _));
        Assert.False(cfg.TryGet<int>("gone", out _));
        Assert.True(cfg.TryGet<int?>("n", out int? n));
        Assert.Equal(300, n);
        Assert.Equal("key", Assert.Throws<ConfigForgeException>(() => cfg.Get<int>("gone")).Name);
        Assert.Throws<ArgumentException>(() => cfg.Get<Dictionary<string, int>>("n"));
        Assert.Equal(("300", "1.5", "true", "::1", null), (cfg["n"], cfg["r"], cfg["b"], cfg["s"], cfg["gone"]));
        Assert.Equal("file", cfg.Where("n"));
        Assert.Null(cfg.Where("gone"));
    }
}
