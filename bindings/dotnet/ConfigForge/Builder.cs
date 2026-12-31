// Sources and definitions, gathered; resolved once, by Create.
using System;
using System.Collections;
using System.Collections.Generic;
using System.Diagnostics.CodeAnalysis;
using System.Globalization;
using System.Runtime.InteropServices;
using System.Text;

namespace ConfigForge;

/// <summary>Source ranks: lower wins.</summary>
public static class Rank
{
    /// <summary>Above everything: a program's own overrides.</summary>
    public const int Override = -10;
    /// <summary>The command line.</summary>
    public const int Cli = 0;
    /// <summary>The environment.</summary>
    public const int Env = 10;
    /// <summary>A user's file.</summary>
    public const int UserFile = 20;
    /// <summary>A system-wide file.</summary>
    public const int SysFile = 30;
    /// <summary>Below every source.</summary>
    public const int Default = 40;
}

/// <summary>A definition's flags.</summary>
[Flags]
public enum DefineFlags : uint
{
    /// <summary>None.</summary>
    None = 0,
    /// <summary>A value must come from a source.</summary>
    Required = 1u << 0,
    /// <summary>The value is never shown.</summary>
    Sensitive = 1u << 1,
    /// <summary>The key is on its way out.</summary>
    Deprecated = 1u << 2,
    /// <summary>The value is not kept.</summary>
    Transient = 1u << 3,
    /// <summary>A change takes a restart.</summary>
    Restart = 1u << 4,

    /// <summary>Of a list: no value is in it twice.</summary>
    Unique = 1u << 5,

    /// <summary>A relative path in a file is relative to that file.</summary>
    FileRelative = 1u << 6,

    /// <summary>Each time an int's option stands on the command line adds one:
    /// <c>-vvv</c> is 3.</summary>
    Counted = 1u << 7,

    /// <summary>A text with allowed values: the program's command, the first argument
    /// without a dash. The table of its name has its keys.</summary>
    Command = 1u << 8,

    /// <summary>Not in the usage, a sample or a shell's completion; read like any other
    /// key.</summary>
    Hidden = 1u << 9,

    /// <summary>A document may have a null here, which says nothing: the sources below
    /// and the default count (2.9).</summary>
    Nullable = 1u << 10,

    /// <summary>Its name says that it is a secret, and it is none.</summary>
    NotSecret = 1u << 11,
}

/// <summary>A file source's flags.</summary>
[Flags]
public enum FileFlags : uint
{
    /// <summary>None: a missing file is an error.</summary>
    None = 0,
    /// <summary>The file may be absent.</summary>
    Optional = 1u << 16,
    /// <summary>For <see cref="Builder.SearchUp"/>: a file that somebody else could have
    /// put there is refused, where the platform can say.</summary>
    TrustedDir = 1u << 17,
    /// <summary>A large file is read a window at a time and not whole.</summary>
    Stream = 1u << 19,
    /// <summary>The names in the file are made into keys: <c>Label</c> into label and
    /// <c>creation date</c> into creation_date; two that are one key are refused.</summary>
    FoldNames = 1u << 20,
    /// <summary>Compressed bytes are refused. One of the three Compressed flags is
    /// given at most; without one the name says, then the bytes.</summary>
    CompressedNone = 1u << 28,
    /// <summary>The file is gzip, whatever it is called.</summary>
    CompressedGzip = 2u << 28,
    /// <summary>The file is zstd, whatever it is called.</summary>
    CompressedZstd = 3u << 28,
}

/// <summary>What a key no definition names does.</summary>
public enum UnknownPolicy
{
    /// <summary>Kept: shared files carry others' keys.</summary>
    Ignore = 0,
    /// <summary>Kept, with a warning.</summary>
    Warn = 1,
    /// <summary>Refused at Create.</summary>
    Reject = 2,
}

/// <summary>Sources and definitions, gathered, then resolved once by
/// <see cref="Create"/>, which is where every error is thrown.</summary>
public sealed class Builder : IDisposable
{
    private BuilderHandle? b;

    /// <summary>An empty builder.</summary>
    public Builder()
    {
        ErrorLayout.Check();
        b = new BuilderHandle(Native.cf_build(IntPtr.Zero));
        if (b.IsInvalid)
        {
            throw new OutOfMemoryException("configforge: no room for a builder");
        }
    }

    private Builder(BuilderHandle handle) => b = handle;

    /// <summary>The usual sources for an application: this process's command
    /// line, its environment and its files, by the library's
    /// conventions.</summary>
    public static Builder App(string name) => App(name, Environment.GetCommandLineArgs());

    /// <summary>The same with a command line that is given. As in C,
    /// <paramref name="argv"/> begins with the program's name, which
    /// <c>Main</c>'s <c>args</c> do not: <c>[name, .. args]</c>.</summary>
    public static Builder App(string name, string[] argv)
    {
        ArgumentNullException.ThrowIfNull(name);
        ArgumentNullException.ThrowIfNull(argv);
        ErrorLayout.Check();
        var pins = new Pins();
        IntPtr n;
        IntPtr a;
        try
        {
            n = pins.Text(name);
            a = pins.Array(Texts(pins, argv));
        }
        catch
        {
            pins.Free();
            throw;
        }
        var handle = new BuilderHandle(Native.cf_app_builder(n, argv.Length, a));
        if (handle.IsInvalid)
        {
            pins.Free();
            throw new OutOfMemoryException("configforge: no room for a builder");
        }
        handle.Pins.Adopt(pins);
        return new Builder(handle);
    }

    private BuilderHandle Live() =>
        b ?? throw new InvalidOperationException("this builder was already consumed");

    private static List<IntPtr> Texts(Pins pins, IEnumerable<string> items)
    {
        var list = new List<IntPtr>();
        foreach (string s in items)
        {
            list.Add(pins.Text(s));
        }
        return list;
    }

    /// <summary>A file that the program writes too, through <see cref="Edit"/>: it may
    /// be missing until the first write. It is the program's own: a write keeps its
    /// values and not its comments.</summary>
    public Builder Overrides(string name, int rank, string path)
    {
        BuilderHandle h = Live();
        IntPtr n = h.Pins.Text(name);
        if (Native.cf_builder_overrides(h.DangerousGetHandle(), n, rank, h.Pins.Text(path)) != 0)
        {
            _ = Native.cf_builder_writable(h.DangerousGetHandle(), n);
        }
        return this;
    }

    /// <summary>Command-line arguments as a source.</summary>
    public Builder Cli(string name, int rank, string[] argv)
    {
        ArgumentNullException.ThrowIfNull(argv);
        BuilderHandle h = Live();
        _ = Native.cf_builder_cli(h.DangerousGetHandle(), h.Pins.Text(name), rank, argv.Length,
                                  h.Pins.Array(Texts(h.Pins, argv)));
        return this;
    }

    /// <summary>A snapshot of the process environment. Variables that start
    /// with <paramref name="prefix"/> supply configuration keys.</summary>
    public Builder Env(string name, int rank, string prefix)
    {
        BuilderHandle h = Live();
        var environment = new List<IntPtr>();
        foreach (DictionaryEntry entry in Environment.GetEnvironmentVariables())
        {
            if (entry.Key is string key && entry.Value is string value)
            {
                environment.Add(h.Pins.Text($"{key}={value}"));
            }
        }
        // The C builder borrows the full environment (also used by file
        // extensions). Pins transfers it from the builder to the config.
        _ = Native.cf_builder_env(h.DangerousGetHandle(), h.Pins.Text(name), rank,
                                  h.Pins.Text(prefix), h.Pins.Array(environment));
        return this;
    }

    /// <summary>A file, its format from its extension.</summary>
    public Builder File(string name, int rank, string path, FileFlags flags = FileFlags.None)
    {
        BuilderHandle h = Live();
        _ = Native.cf_builder_file(h.DangerousGetHandle(), h.Pins.Text(name), rank,
                                   h.Pins.Text(path), IntPtr.Zero, (uint)flags);
        return this;
    }

    /// <summary>A program's files from where its platform keeps them, <c>config.toml</c>
    /// of the system and of the user, and a profile's; one that is not there is no
    /// error.</summary>
    public Builder AppFiles(string name, string format)
    {
        BuilderHandle h = Live();
        _ = Native.cf_builder_app_files(h.DangerousGetHandle(), h.Pins.Text(name),
                                        h.Pins.Text(format));
        return this;
    }

    /// <summary>A file looked for from the directory <paramref name="from"/>, null for the
    /// current one, up to the root of its project: the nearest directory with one of
    /// <paramref name="files"/> gives it. The root has one of <paramref name="roots"/>,
    /// null for <c>.git</c>; nothing above it is read, and without one only
    /// <paramref name="from"/> itself is.</summary>
    public Builder SearchUp(string name, int rank, string[] files, FileFlags flags = FileFlags.None,
                            string? from = null, string[]? roots = null)
    {
        ArgumentNullException.ThrowIfNull(files);
        BuilderHandle h = Live();
        _ = Native.cf_builder_search_up(
            h.DangerousGetHandle(), h.Pins.Text(name), rank,
            from is null ? IntPtr.Zero : h.Pins.Text(from), h.Pins.Array(Texts(h.Pins, files)),
            roots is null ? IntPtr.Zero : h.Pins.Array(Texts(h.Pins, roots)), (uint)flags);
        return this;
    }

    /// <summary>The file that the value of <paramref name="key"/> chooses: the value goes
    /// in the place of the <c>*</c> in <paramref name="pattern"/>, <c>conf/db-*.toml</c>.
    /// It is a name of letters, digits, <c>_</c> and <c>-</c>; with none, no file is
    /// read. <paramref name="under"/> as in <see cref="FilePart"/>.</summary>
    public unsafe Builder FileBy(string key, string pattern, int rank = Rank.UserFile,
                                 string? under = null, FileFlags flags = FileFlags.None,
                                 string? name = null)
    {
        BuilderHandle h = Live();
        NativeFileOptions o = default;
        Native.cf_file_source_options_init_sized(&o, (nuint)sizeof(NativeFileOptions));
        o.Flags = (uint)flags;
        o.Under = h.Pins.Text(under);
        _ = Native.cf_builder_file_by(h.DangerousGetHandle(), h.Pins.Text(name), rank,
                                      h.Pins.Text(key), h.Pins.Text(pattern), &o);
        return this;
    }

    /// <summary>In every file added after this, <c>[profile.production]</c> is over the
    /// keys beside it when that is the profile. <paramref name="active"/> is its name,
    /// "" for none; null finds it in the command line and the environment, as
    /// <see cref="AppFiles"/> does. <paramref name="table"/> is what the table is
    /// called.</summary>
    public Builder Profiles(string? active = null, string table = "profile")
    {
        BuilderHandle h = Live();
        _ = Native.cf_builder_profiles(h.DangerousGetHandle(), h.Pins.Text(table),
                                       h.Pins.Text(active));
        return this;
    }

    /// <summary><c>${name::text}</c> in a value is what <paramref name="decode"/> makes
    /// of the text: a file that anybody may read then has one secret in it, and the key
    /// to it is the program's. The key of such a value must be sensitive, unless
    /// <paramref name="secret"/> is false. One that throws refuses the text; the message
    /// has the exception's type and not what it says, which may have the text in
    /// it.</summary>
    public unsafe Builder Decoder(string name, Func<string, string> decode, bool secret = true)
    {
        ArgumentNullException.ThrowIfNull(decode);
        BuilderHandle h = Live();
        int Call(byte* text, nuint n, byte* made, nuint cap, nuint* need, IntPtr user,
                 byte* why, nuint whycap)
        {
            byte[] bytes;
            int result = 1;
            try
            {
                bytes = Encoding.UTF8.GetBytes(
                    decode(Encoding.UTF8.GetString(text, checked((int)n))));
            }
#pragma warning disable CA1031 // no exception may pass the C frames
            catch (Exception e)
#pragma warning restore CA1031
            {
                bytes = Encoding.ASCII.GetBytes($"its decoder threw {e.GetType().Name}\0");
                made = why;
                cap = whycap;
                result = 0;
            }
            if (result != 0)
            {
                *need = (nuint)bytes.Length;
            }
            if ((nuint)bytes.Length <= cap)
            {
                bytes.CopyTo(new Span<byte>(made, bytes.Length));
            }
            return result;
        }
        _ = Native.cf_builder_decoder(h.DangerousGetHandle(), h.Pins.Text(name),
                                      h.Pins.Call(Call), IntPtr.Zero, secret ? 0u : 1u);
        return this;
    }

    /// <summary>The table <paramref name="part"/> of a file, <c>tool.myapp</c>, as if
    /// it were the file, with every key of it under <paramref name="under"/>; null
    /// for either is none. The names outside the part need not be keys, and a file
    /// without it has none.</summary>
    public unsafe Builder FilePart(string name, int rank, string path, string? part,
                                   string? under = null, FileFlags flags = FileFlags.None)
    {
        BuilderHandle h = Live();
        NativeFileOptions o = default;
        Native.cf_file_source_options_init_sized(&o, (nuint)sizeof(NativeFileOptions));
        o.Flags = (uint)flags;
        o.Part = part is null ? IntPtr.Zero : h.Pins.Text(part);
        o.Under = under is null ? IntPtr.Zero : h.Pins.Text(under);
        _ = Native.cf_builder_file_with(h.DangerousGetHandle(), h.Pins.Text(name), rank,
                                        h.Pins.Text(path), &o);
        return this;
    }

    /// <summary>Values the program holds, as a source: each written as the
    /// text a file would hold, and typed by the definitions.</summary>
    public Builder Memory(string name, int rank, IReadOnlyDictionary<string, object> values)
    {
        ArgumentNullException.ThrowIfNull(values);
        BuilderHandle h = Live();
        var flat = new List<IntPtr>(values.Count * 2);
        foreach (KeyValuePair<string, object> kv in values)
        {
            flat.Add(h.Pins.Text(kv.Key));
            flat.Add(h.Pins.Text(TextOf(kv.Value)));
        }
        // cf_pair is two pointers; the array's last entry is never read.
        _ = Native.cf_builder_memory(h.DangerousGetHandle(), h.Pins.Text(name), rank,
                                     h.Pins.Array(flat), (nuint)values.Count);
        return this;
    }

    // A real that equals an integer keeps saying it is one: "1.0", not "1",
    // which the library would take for an integer.
    private static string RealText(IFormattable v)
    {
        string s = v.ToString(null, CultureInfo.InvariantCulture);
        return s.IndexOfAny(new[] { '.', 'E', 'N', 'y' }) < 0 ? s + ".0" : s;
    }

    private static string TextOf(object v) => v switch
    {
        bool x => x ? "true" : "false",
        double or float or Half => RealText((IFormattable)v),
        IFormattable f => f.ToString(null, CultureInfo.InvariantCulture),
        _ => v.ToString() ?? "",
    };

    /// <summary>A boolean key with its default.</summary>
    public Builder DefineBool(string key, bool value = false,
                              DefineFlags flags = DefineFlags.None)
    {
        BuilderHandle h = Live();
        _ = Native.cf_builder_bool(h.DangerousGetHandle(), h.Pins.Text(key), value ? 1 : 0,
                                   (uint)flags);
        return this;
    }

    /// <summary>An integer key with its default and, when min &lt; max, its
    /// range.</summary>
    public Builder DefineInt(string key, long value = 0, long min = 0, long max = 0,
                             DefineFlags flags = DefineFlags.None)
    {
        BuilderHandle h = Live();
        _ = Native.cf_builder_int(h.DangerousGetHandle(), h.Pins.Text(key), value, min, max,
                                  (uint)flags);
        return this;
    }

    /// <summary>A text key with its default, or none.</summary>
    public Builder DefineText(string key, string? value = null,
                              DefineFlags flags = DefineFlags.None)
    {
        BuilderHandle h = Live();
        _ = Native.cf_builder_text(h.DangerousGetHandle(), h.Pins.Text(key), h.Pins.Text(value),
                                   (uint)flags);
        return this;
    }

    /// <summary>A real key with its default and, when min &lt; max, its range.
    /// Throws <see cref="NotSupportedException"/> where the library was built
    /// without reals.</summary>
    public Builder DefineReal(string key, double value = 0.0, double min = 0.0,
                              double max = 0.0, DefineFlags flags = DefineFlags.None)
    {
        BuilderHandle h = Live();
        try
        {
            _ = Native.cf_builder_real(h.DangerousGetHandle(), h.Pins.Text(key), value, min,
                                       max, (uint)flags);
        }
        catch (EntryPointNotFoundException e)
        {
            throw new NotSupportedException("the native library was built without reals", e);
        }
        return this;
    }

    /// <summary>The contract from a JSON Schema text.</summary>
    public Builder Schema(string text, string name = "<schema>")
    {
        ArgumentNullException.ThrowIfNull(text);
        BuilderHandle h = Live();
        IntPtr t = h.Pins.Text(text);
        _ = Native.cf_builder_schema(h.DangerousGetHandle(), t,
                                     (nuint)System.Text.Encoding.UTF8.GetByteCount(text),
                                     h.Pins.Text(name));
        return this;
    }

    /// <summary>The contract from a JSON Schema file.</summary>
    public Builder SchemaFile(string path)
    {
        BuilderHandle h = Live();
        _ = Native.cf_builder_schema_file(h.DangerousGetHandle(), h.Pins.Text(path));
        return this;
    }

    /// <summary>A key for each property of <typeparamref name="T"/>, as
    /// <see cref="Config.Load{T}"/> has it. With <see cref="Config.Read{T}()"/> it
    /// is Load for a program that keeps its <see cref="Config"/>. Throws
    /// <see cref="ArgumentException"/> for a type that cannot be a contract.</summary>
    [RequiresUnreferencedCode(Scalar.Reflects)]
    [RequiresDynamicCode(Scalar.Reflects)]
    public Builder Define<T>() where T : notnull
    {
        BuilderHandle h = Live();
        Contract.Of(typeof(T)).Define(h.DangerousGetHandle(), h.Pins);
        return this;
    }

    /// <summary><see cref="Define{T}()"/> with every key under
    /// <paramref name="under"/>, for a second value of the same type: <c>cache.a</c>
    /// and <c>cache.b</c>.</summary>
    [RequiresUnreferencedCode(Scalar.Reflects)]
    [RequiresDynamicCode(Scalar.Reflects)]
    public Builder Define<T>(string under) where T : notnull
    {
        BuilderHandle h = Live();
        Contract.Of(typeof(T), Native.Whole(under)).Define(h.DangerousGetHandle(), h.Pins);
        return this;
    }

    /// <summary>A <typeparamref name="T"/> from this builder's sources, which it
    /// consumes.</summary>
    [RequiresUnreferencedCode(Scalar.Reflects)]
    [RequiresDynamicCode(Scalar.Reflects)]
    public T Load<T>() where T : notnull
    {
        using Config c = Define<T>().Create();
        return c.Read<T>();
    }

    /// <summary>One more option that gives <paramref name="key"/>, without its dashes:
    /// <c>Alias("port", "p")</c> is <c>-p 80</c> and <c>-p80</c>, and flags of one
    /// letter are one word, <c>-xvf</c>. The key is defined before.</summary>
    public Builder Alias(string key, string name)
    {
        BuilderHandle h = Live();
        _ = Native.cf_builder_alias(h.DangerousGetHandle(), h.Pins.Text(key),
                                    h.Pins.Text(name));
        return this;
    }

    /// <summary>The next argument without a dash gives <paramref name="key"/>; a list
    /// takes all that are left. One more than the program takes is then refused.</summary>
    public Builder Argument(string key)
    {
        BuilderHandle h = Live();
        _ = Native.cf_builder_argument(h.DangerousGetHandle(), h.Pins.Text(key));
        return this;
    }

    /// <summary>What a table of keys is for, or a command:
    /// <c>Describe("server", "Where it listens")</c>. The usage has its keys under that
    /// line. The keys are defined before.</summary>
    public Builder Describe(string table, string text)
    {
        BuilderHandle h = Live();
        _ = Native.cf_builder_describe(h.DangerousGetHandle(), h.Pins.Text(table),
                                       h.Pins.Text(text));
        return this;
    }

    /// <summary>An environment variable that also gives <paramref name="key"/>, by
    /// its whole name: <c>EnvName("server.port", "PORT")</c>. The key is defined
    /// before.</summary>
    public Builder EnvName(string key, string name)
    {
        BuilderHandle h = Live();
        _ = Native.cf_builder_env_name(h.DangerousGetHandle(), h.Pins.Text(key),
                                       h.Pins.Text(name));
        return this;
    }

    /// <summary>What a key no definition names does.</summary>
    public Builder Unknown(UnknownPolicy policy)
    {
        Native.cf_builder_unknown(Live().DangerousGetHandle(), (int)policy);
        return this;
    }

    /// <summary>Lower limits for every document: levels of nesting, the document the
    /// first, and bytes of keys and values. 0 keeps the usual one, and for
    /// <paramref name="maxWriteDepth"/>, of a document that is written, it is the depth of
    /// the readers. Throws for a depth past the library's own.</summary>
    public Builder DocumentLimits(int maxDepth = 0, long maxBytes = 0, int maxWriteDepth = 0)
    {
        ArgumentOutOfRangeException.ThrowIfNegative(maxDepth);
        ArgumentOutOfRangeException.ThrowIfNegative(maxBytes);
        ArgumentOutOfRangeException.ThrowIfNegative(maxWriteDepth);
        IntPtr b = Live().DangerousGetHandle();
        if (Native.cf_builder_document_limits(b, (nuint)maxDepth, checked((nuint)maxBytes)) == 0)
        {
            throw new ArgumentOutOfRangeException(nameof(maxDepth), maxDepth,
                                                  "past the most the library takes");
        }
        if (Native.cf_builder_document_write_depth(b, (nuint)maxWriteDepth) == 0)
        {
            throw new ArgumentOutOfRangeException(nameof(maxWriteDepth), maxWriteDepth,
                                                  "past the most the library takes");
        }
        return this;
    }

    /// <summary>Makes it an error of <see cref="Create"/> that an optional source, by
    /// its name or its path, is not there, or that no source gives a key. Null is every
    /// optional source and every key left with no value.</summary>
    public Builder MissingIsError(string? what = null)
    {
        const int error = 40; // CF_LOG_ERROR
        if (Native.cf_builder_missing(Live().DangerousGetHandle(),
                                      what is null ? null : Native.Whole(what), error) == 0)
        {
            throw new OutOfMemoryException("no room for the level");
        }
        return this;
    }

    /// <summary>Resolves everything, once. The builder is spent whatever
    /// happens. Throws <see cref="ConfigForgeException"/>, which names the
    /// key and the place.</summary>
    public Config Create()
    {
        BuilderHandle h = Live();
        b = null;
        var pins = h.Pins.Release();
        IntPtr raw = h.Take();
        h.Dispose();
        using var err = new ErrorBuffer();
        IntPtr cfg = Native.cf_builder_create(raw, err.Pointer);
        if (cfg == IntPtr.Zero)
        {
            pins.Free();
            throw err.ToException();
        }
        return new Config(new ConfigHandle(cfg, pins));
    }

    /// <summary>Lets go of a builder that was never created.</summary>
    public void Dispose()
    {
        b?.Dispose();
        b = null;
    }
}
