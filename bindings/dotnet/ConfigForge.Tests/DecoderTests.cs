// Builder.Decoder (Y-79, D-300).
using System;
using System.Collections.Generic;
using ConfigForge;
using Xunit;

namespace ConfigForge.Tests;

public sealed class DecoderTests
{
    private static Config Build(string text, Func<string, string> decode, bool secret = true) =>
        new Builder().Memory("file", Rank.UserFile, new Dictionary<string, object> { ["key"] = text })
            .DefineText("key", "", flags: secret ? DefineFlags.Sensitive : DefineFlags.None)
            .Decoder("vault", decode, secret).Create();

    [Fact]
    public void Values()
    {
        using Config a = Build("a ${vault::x}", t => t + "\u00e9");
        GC.Collect();
        Assert.Equal("a x\u00e9", a.GetText("key"));
        using Config b = Build("${vault::x}", _ => new string('z', 9000), false);
        Assert.Equal(9000, b.GetText("key")!.Length);
    }

    [Fact]
    public void Refused()
    {
        var e = Assert.Throws<ConfigForgeException>(
            () => Build("${vault::TOP}", t => throw new FormatException(t)));
        Assert.Contains("FormatException", e.Message);
        Assert.DoesNotContain("TOP", e.Message);
    }
}
