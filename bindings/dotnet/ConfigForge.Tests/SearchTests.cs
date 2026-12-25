// Builder.SearchUp (Y-77, D-298) and Builder.AppFiles.
using System;
using System.IO;
using ConfigForge;
using Xunit;

namespace ConfigForge.Tests;

public sealed class SearchTests : IDisposable
{
    private readonly string top = Directory.CreateTempSubdirectory("cf-search-").FullName;
    private readonly string deep;

    public SearchTests()
    {
        deep = Path.Combine(top, "p", "a", "b");
        Directory.CreateDirectory(deep);
        Directory.CreateDirectory(Path.Combine(top, "p", ".git"));
        File.WriteAllText(Path.Combine(top, "app.ini"), "n = 9\n");
        File.WriteAllText(Path.Combine(top, "p", "app.ini"), "n = 1\n");
        File.WriteAllText(Path.Combine(top, "p", "a", "x.ini"), "n = 2\n");
    }

    public void Dispose() => Directory.Delete(top, true);

    [Theory]
    [InlineData(1, null, "app.ini")]
    [InlineData(2, null, "app.ini", "x.ini")]
    [InlineData(0, "b", "app.ini")]
    [InlineData(0, "no-such-marker", "app.ini")]
    public void UpToTheRoot(long want, string? root, params string[] files)
    {
        using Config cfg = new Builder().DefineInt("n", 0, 0, 100)
            .SearchUp("project", Rank.UserFile, files, FileFlags.Optional, deep,
                      root is null ? null : [root])
            .Create();
        Assert.Equal(want, cfg.GetInt("n"));
    }

    [Fact]
    public void Refused()
    {
        Assert.Throws<ConfigForgeException>(
            () => new Builder().SearchUp("p", Rank.UserFile, ["app.ini"], from: "rel").Create());
        Assert.Throws<ConfigForgeException>(() => new Builder().AppFiles("..", "ini").Create());
    }

    [Fact]
    public void NoAppFiles()
    {
        using Config cfg = new Builder().DefineInt("n", 3, 0, 100).AppFiles("cf-no-such-program", "ini").Create();
        Assert.Equal(3, cfg.GetInt("n"));
    }
}
