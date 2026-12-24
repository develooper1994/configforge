// The provider for Microsoft.Extensions.Configuration (Y-55): keys, IOptions<T>,
// and a reload that tells of a change and survives a refusal.
using System;
using System.Collections.Generic;
using System.Threading;
using ConfigForge;
using ConfigForge.Extensions.Configuration;
using Microsoft.Extensions.Configuration;
using Microsoft.Extensions.DependencyInjection;
using Microsoft.Extensions.Options;
using Xunit;

namespace ConfigForge.Tests;

public class ConfigurationTests
{
    public sealed class Options
    {
        public int ServerPort { get; set; } = 8080;
        public string[] Tags { get; set; } = ["a", "b"];
        public Inner Inner { get; set; } = new();
    }

    public sealed class Inner
    {
        public string LogLevel { get; set; } = "info";
        public double Rate { get; set; } = 0.5;
    }

    [Fact]
    public void Keys()
    {
        IConfigurationRoot root = new ConfigurationBuilder().AddConfigForge(
            () => new Builder().DefineInt("server.port", 8080, 1, 65535).DefineBool("tls_on", true)).Build();
        Assert.Equal("8080", root["server:port"]);
        Assert.Equal("true", root["TLS_ON"]);
        Assert.Null(root["server:host"]);
    }

    [Fact]
    public void ThroughOptions()
    {
        IConfigurationRoot root = new ConfigurationBuilder()
            .AddConfigForge<Options>("cfopt", ["--server_port=9", "--inner.log_level=debug"]).Build();
        using ServiceProvider services = new ServiceCollection().Configure<Options>(root).BuildServiceProvider();
        Options o = services.GetRequiredService<IOptions<Options>>().Value;
        Assert.Equal(9, o.ServerPort);
        Assert.Equal("debug", o.Inner.LogLevel);
        Assert.Equal(0.5, o.Inner.Rate);
        // The binder appends to an array that has items; the provider's two follow.
        Assert.Equal(new[] { "a", "b", "a", "b" }, o.Tags);
        Assert.Throws<ConfigForgeException>(
            () => new ConfigurationBuilder().AddConfigForge<Options>("cfopt", ["--nope=9"]).Build());
    }

    [Fact]
    public void Reload()
    {
        int port = 1;
        int told = 0;
        IConfigurationRoot root = new ConfigurationBuilder().AddConfigForge(
            () => new Builder().DefineInt("port", 1, 1, 9).Memory(
                "m", Rank.UserFile, new Dictionary<string, object> { ["port"] = Volatile.Read(ref port) })).Build();
        using IDisposable _ = Microsoft.Extensions.Primitives.ChangeToken.OnChange(root.GetReloadToken, () => ++told);
        port = 2;
        root.Reload();
        Assert.Equal("2", root["port"]);
        Assert.True(told > 0);
        port = 99;
        Assert.Throws<ConfigForgeException>(() => root.Reload());
        Assert.Equal("2", root["port"]);
    }

    [Fact]
    public void TimedReload()
    {
        int port = 1;
        using var changed = new ManualResetEventSlim();
        using var refused = new ManualResetEventSlim();
        IConfigurationRoot root = new ConfigurationBuilder().AddConfigForge(
            () => new Builder().DefineInt("port", 1, 1, 9).Memory(
                "m", Rank.UserFile, new Dictionary<string, object> { ["port"] = Volatile.Read(ref port) }),
            s =>
            {
                s.ReloadEvery = TimeSpan.FromMilliseconds(20);
                s.OnRefused = _ => refused.Set();
            }).Build();
        using var root2 = (IDisposable)root;
        using IDisposable _ = Microsoft.Extensions.Primitives.ChangeToken.OnChange(root.GetReloadToken, changed.Set);
        Volatile.Write(ref port, 99);
        Assert.True(refused.Wait(TimeSpan.FromSeconds(20)));
        Assert.Equal("1", root["port"]);
        Volatile.Write(ref port, 3);
        Assert.True(changed.Wait(TimeSpan.FromSeconds(20)));
        Assert.Equal("3", root["port"]);
    }
}
