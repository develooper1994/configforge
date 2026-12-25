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

    /// <summary>Builder.FileBy (Y-81, D-302).</summary>
    [Fact]
    public void FileBy()
    {
        File.WriteAllText(Path.Combine(top, "db-a.ini"), "n = 7\n");
        using Config cfg = new Builder().DefineText("db", "a")
            .FileBy("db", Path.Combine(top, "db-*.ini"), under: "c").Create();
        Assert.Equal(7, cfg.GetInt("c.n"));
    }

    /// <summary>Builder.Profiles (Y-80, D-301).</summary>
    [Theory]
    [InlineData("live", 2)]
    [InlineData("", 1)]
    [InlineData(null, 1)]
    public void Profiles(string? active, long want)
    {
        string path = Path.Combine(top, "p.ini");
        File.WriteAllText(path, "n = 1\n[profile.live]\nn = 2\n");
        using Config cfg = new Builder().DefineInt("n", 0, 0, 100).Profiles(active)
            .File("file", Rank.UserFile, path).Create();
        Assert.Equal(want, cfg.GetInt("n"));
    }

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
