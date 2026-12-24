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
        public Dictionary<string, int> M { get; set; } = [];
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
