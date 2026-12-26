// Config.Edit (Y-76, D-297): a change to one source, and an object written back.
using System;
using System.Collections.Generic;
using System.IO;
using System.Net;
using ConfigForge;
using Xunit;

namespace ConfigForge.Tests;

public sealed class EditTests : IDisposable
{
    private readonly string file = $"cf-edit-{Guid.NewGuid():N}.json";

    public void Dispose() => File.Delete(file);

    public enum Verb
    {
        Serve,
        Build,
    }

    public sealed record Peer(string Host = "h", float Load = 0.5f);

    public sealed class Window
    {
        [Secret]
        public string? Token { get; set; }
        public int Width { get; set; } = 640;
        public Verb Verb { get; set; }
        public TimeSpan Wait { get; set; } = TimeSpan.FromSeconds(5);
        public IPAddress Address { get; set; } = IPAddress.Loopback;
        public decimal Price { get; set; } = 1.10m;
        public List<string> Recent { get; set; } = ["z"];
        public List<decimal> Rates { get; set; } = [];
        public Peer[] Peers { get; set; } = [];
        public Dictionary<string, Peer> By { get; set; } = [];
        public Dictionary<string, int> Labels { get; set; } = [];
        public Peer Home { get; set; } = new();
    }

    private Config Open() => new Builder().Overrides("user", Rank.UserFile, file).Define<Window>("ui").Create();

    private static void Same(Window a, Window b)
    {
        Assert.Equal((a.Token, a.Width, a.Verb, a.Wait, a.Address, a.Price, a.Home),
                     (b.Token, b.Width, b.Verb, b.Wait, b.Address, b.Price, b.Home));
        Assert.Equal(a.Recent, b.Recent);
        Assert.Equal(a.Peers, b.Peers);
        Assert.Equal(a.By, b.By);
        Assert.Equal(a.Labels, b.Labels);
    }

    [Fact]
    public void AnObjectWrittenBack()
    {
        var w = new Window();
        using (Config cfg = Open())
        {
            using Edit none = cfg.Edit("user");
            Assert.Equal(0, none.Put(cfg.Read<Window>("ui"), "ui").Count);
            w = new Window
            {
                Token = "hunter2",
                Width = 800,
                Verb = Verb.Build,
                Wait = TimeSpan.FromMilliseconds(1500),
                Address = IPAddress.IPv6Loopback,
                Price = 2.25m,
                Recent = ["a", "b"],
                Peers = [new("i", 0.1f), new("j")],
                By = { ["x"] = new("k", 2) },
                Labels = { ["k"] = 1, ["l"] = 2 },
                Home = new(Load: 1.25f),
            };
            using Edit e = cfg.Edit("user");
            e.Put(w, "ui").Commit("test");
        }
        using Config second = Open();
        Window again = second.Read<Window>("ui");
        Same(w, again);
        Assert.Equal(0.1, second.GetReal("ui.peers.0.load"));
        Assert.Equal("default", second.Where("ui.home.host"));

        again.Token = null;
        again.Recent.RemoveAt(0);
        again.Peers = again.Peers[1..];
        _ = again.Labels.Remove("k");
        using (Edit e = second.Edit("user"))
        {
            e.Put(again, "ui").Commit();
        }
        using Config last = Open();
        Same(again, last.Read<Window>("ui"));
    }

    [Fact]
    public void WhatCannotBeWritten()
    {
        using Config cfg = Open();
        using Edit e = cfg.Edit("user");
        Assert.Equal("ui.labels", Assert.Throws<ConfigForgeException>(
            () => e.Put(new Window { Labels = { ["a.b"] = 1 } }, "ui")).Key);
        Assert.Equal("ui.recent.0", Assert.Throws<ConfigForgeException>(
            () => e.Put(new Window { Recent = [null!] }, "ui")).Key);
        Assert.Equal("ui.price", Assert.Throws<ConfigForgeException>(
            () => e.Put(new Window { Price = 0.1234567890123456789m }, "ui")).Key);
        // It rounds to the double that the configuration has, and is not the default.
        Assert.Equal("ui.price", Assert.Throws<ConfigForgeException>(
            () => e.Put(new Window { Price = 1.1000000000000000000000000001m }, "ui")).Key);
        using Edit nobody = cfg.Edit("nobody");
        Assert.Throws<ConfigForgeException>(() => nobody.Set("ui.width", 1).Commit());
        using Edit fly = cfg.Edit("user");
        Assert.Throws<ConfigForgeException>(() => fly.Set("ui.verb", "fly").Commit());
        Assert.Throws<InvalidOperationException>(() => fly.Commit());
        Assert.False(File.Exists(file));
    }

    [Fact]
    public void ADecimalOfTheSameDouble()
    {
        File.WriteAllText(file, """{"ui": {"price": 0.100000000000000001, "rates": [0.100000000000000001]}}""");
        using (Config cfg = Open())
        {
            Window w = cfg.Read<Window>("ui");
            Assert.Equal(0.100000000000000001m, w.Price);
            using Edit none = cfg.Edit("user");
            Assert.Equal(0, none.Put(w, "ui").Count);
            using Edit list = cfg.Edit("user");
            Assert.Equal("ui.rates.0", Assert.Throws<ConfigForgeException>(
                () => list.Put(new Window { Price = w.Price, Rates = [0.1m] }, "ui")).Key);
            w.Price = 0.1m;
            using Edit e = cfg.Edit("user");
            Assert.Equal(1, e.Put(w, "ui").Count);
            e.Commit();
        }
        Assert.Matches("\"price\": *0\\.1\\b", File.ReadAllText(file));
        using Config again = Open();
        Assert.Equal(0.1m, again.Read<Window>("ui").Price);
    }

    [Fact]
    public void KeyByKey()
    {
        Edit e;
        using (Config cfg = Open())
        {
            e = cfg.Edit("user");
        }
        Assert.Equal(4, e.Set("ui.width", 7).Set("ui.price", 1.5).Set("ui.verb", "build").Unset("ui.token").Count);
        Assert.Equal(3, e.Changes().Count);
        e.Commit();
        using Config again = Open();
        Assert.Equal((7L, 1.5, "build"), (again.GetInt("ui.width"), again.GetReal("ui.price"), again.GetText("ui.verb")));
    }
}
