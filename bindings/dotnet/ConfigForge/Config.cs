// A resolved configuration: read, never changed.
using System;
using System.Collections.Generic;
using System.Diagnostics.CodeAnalysis;
using System.Globalization;
using System.Runtime.InteropServices;

namespace ConfigForge;

/// <summary>A resolved configuration. Reading is safe from any thread; use
/// after <see cref="Dispose"/> throws <see cref="ObjectDisposedException"/>.</summary>
public sealed class Config : IDisposable
{
    private readonly ConfigHandle c;

    internal Config(ConfigHandle handle) => c = handle;

    private ConfigHandle Live()
    {
        ObjectDisposedException.ThrowIf(c.IsClosed, this);
        return c;
    }

    internal static ConfigForgeException Refused(int code, string key) =>
        new(code, Native.Text(Native.cf_code_name(code)), key, "",
            $"{key}: {Native.Text(Native.cf_code_description(code))}", "", 0, 0);

    /// <summary>Fills a <typeparamref name="T"/> from the command line
    /// (<c>--server.port=9000</c>), the environment (<c>MYAPP_SERVER__PORT</c>)
    /// and the defaults, and refuses a key the type does not have.
    /// <paramref name="args"/> are Main's, without the program's name. Throws
    /// <see cref="ConfigForgeException"/>, whose message is for the person who
    /// runs the program.
    /// <para>A key is a property's name in lower case with underscores, or
    /// <see cref="ConfigKeyAttribute"/>'s, and a property that is a class of its
    /// own is a section. The default is the property's initial value; one that is
    /// <c>required</c>, has <c>[Required]</c> or starts as null without being
    /// nullable must be set, and a nullable one is null when unset. A record's
    /// parameters are the same, a default being the parameter's. <c>[Range]</c>,
    /// <c>[AllowedValues]</c>, <c>[StringLength]</c>, <c>[Description]</c>,
    /// <see cref="SecretAttribute"/> and <see cref="RestartAttribute"/> say the
    /// rest.</para></summary>
    [RequiresUnreferencedCode(Scalar.Reflects)]
    [RequiresDynamicCode(Scalar.Reflects)]
    public static T Load<[DynamicallyAccessedMembers(
        DynamicallyAccessedMemberTypes.PublicConstructors | DynamicallyAccessedMemberTypes.PublicProperties)] T>(
        string name, string[] args)
        where T : notnull
    {
        ArgumentNullException.ThrowIfNull(name);
        ArgumentNullException.ThrowIfNull(args);
        using Builder b = Builder.App(name, [name, .. args]).Unknown(UnknownPolicy.Reject);
        return b.Load<T>();
    }

    /// <summary>The type's value from a configuration that
    /// <see cref="Builder.Define{T}()"/> gave its contract.</summary>
    [RequiresUnreferencedCode(Scalar.Reflects)]
    [RequiresDynamicCode(Scalar.Reflects)]
    public T Read<T>() where T : notnull => (T)Contract.Of(typeof(T)).Read(this);

    /// <summary>The type's value from the keys that
    /// <see cref="Builder.Define{T}(string)"/> defined under
    /// <paramref name="under"/>.</summary>
    [RequiresUnreferencedCode(Scalar.Reflects)]
    [RequiresDynamicCode(Scalar.Reflects)]
    public T Read<T>(string under) where T : notnull => (T)Contract.Of(typeof(T), Native.Whole(under)).Read(this);

    /// <summary>A change to <paramref name="target"/>, a source by its name. Whether it
    /// can and may be written is asked by <see cref="ConfigForge.Edit.Commit"/>, with the
    /// rest.</summary>
    public Edit Edit(string target) => new(this, Live(), target);

    /// <summary>A key's value as a <typeparamref name="T"/>: any type a property
    /// of <see cref="Load{T}"/>'s can have. Throws
    /// <see cref="ConfigForgeException"/> when the key has none or none that is
    /// one.</summary>
    [RequiresUnreferencedCode(Scalar.Reflects)]
    [RequiresDynamicCode(Scalar.Reflects)]
    public T Get<T>(string key)
    {
        Type t = Nullable.GetUnderlyingType(typeof(T)) ?? typeof(T);
        Scalar? item = Scalar.Of(t);
        bool list = item is null;
        if (list && Contract.ElementOf(t) is { } element)
        {
            item = Scalar.Of(element);
        }
        if (item is null)
        {
            throw new ArgumentException($"configforge: no configuration value is a {t.Name}");
        }
        var one = new Setting { Key = key, Item = item, Declared = t, List = list, Secret = IsSecret(key) };
        return (T)(one.Read(this, []) ?? throw Refused(1, key)); // CF_E_KEY
    }

    /// <summary>Whether the contract says that the key is a secret.</summary>
    internal unsafe bool IsSecret(string key)
    {
        ConfigHandle h = Live();
        bool held = false;
        try
        {
            h.DangerousAddRef(ref held);
            byte[] name = System.Text.Encoding.UTF8.GetBytes(key);
            fixed (byte* p = name)
            {
                NativeDefHead* d = Native.cf_defset_find(Native.cf_defs(h), p, (nuint)name.Length);
                return d is not null && (d->Flags & (uint)DefineFlags.Sensitive) != 0;
            }
        }
        finally
        {
            if (held)
            {
                h.DangerousRelease();
            }
        }
    }

    /// <summary>The number as its document spells it, or as text that reads back as
    /// it; null when the builder kept none.</summary>
    internal string? NumberText(string key)
    {
        ConfigHandle h = Live();
        bool held = false;
        try
        {
            h.DangerousAddRef(ref held);
            return Marshal.PtrToStringUTF8(Native.cf_get_number_text(h, key, IntPtr.Zero));
        }
        finally
        {
            if (held)
            {
                h.DangerousRelease();
            }
        }
    }

    /// <summary>As <see cref="Get{T}"/>, or false when the key has no value or
    /// none that is a <typeparamref name="T"/>.</summary>
    [RequiresUnreferencedCode(Scalar.Reflects)]
    [RequiresDynamicCode(Scalar.Reflects)]
    public bool TryGet<T>(string key, [MaybeNullWhen(false)] out T value)
    {
        try
        {
            value = Get<T>(key);
            return true;
        }
        catch (ConfigForgeException)
        {
            value = default;
            return false;
        }
    }

    /// <summary>A key's value as text, null when it has none.</summary>
    public string? this[string key]
    {
        get
        {
            if (!Has(key))
            {
                return null;
            }
            if (TryGetInt(key, out long i))
            {
                return i.ToString(CultureInfo.InvariantCulture);
            }
            if (Native.cf_try_bool(Live(), key, out int b) == 0)
            {
                return b != 0 ? "true" : "false";
            }
            return Native.cf_try_text(Live(), key, out _, out _) == 0
                ? GetText(key)
                : GetReal(key).ToString("R", CultureInfo.InvariantCulture);
        }
    }

    /// <summary>Every key that has a value, in the order of the keys, with the value
    /// as text; the count of a list the contract declares is left out, as its items
    /// say it. A secret's value is there like any other.</summary>
    public unsafe IReadOnlyList<KeyValuePair<string, string>> Values()
    {
        ConfigHandle h = Live();
        var keys = new List<string>();
        bool held = false;
        try
        {
            h.DangerousAddRef(ref held);
            NativeIter it;
            IntPtr defs = Native.cf_defs(h);
            if (Native.cf_iter_keys(&it, h, IntPtr.Zero) != 0)
            {
                while (Native.cf_iter_next(&it) != 0)
                {
                    string key = System.Text.Encoding.UTF8.GetString(it.Key, checked((int)it.KeyLength));
                    if (!key.EndsWith(".count", StringComparison.Ordinal) || defs == IntPtr.Zero ||
                        Native.cf_defset_list(defs, it.Key, it.KeyLength) == IntPtr.Zero)
                    {
                        keys.Add(key);
                    }
                }
            }
        }
        finally
        {
            if (held)
            {
                h.DangerousRelease();
            }
        }
        return keys.ConvertAll(k => KeyValuePair.Create(k, this[k] ?? ""));
    }

    /// <summary>The names right under a key, each once and in the order of the keys:
    /// auth and cache where plugins.auth.size and plugins.cache.size have values.</summary>
    public unsafe IReadOnlyList<string> Children(string key)
    {
        byte[] prefix = System.Text.Encoding.UTF8.GetBytes(Native.Whole(key) + "\0");
        ConfigHandle h = Live();
        var names = new List<string>();
        bool held = false;
        try
        {
            h.DangerousAddRef(ref held);
            NativeIter it;
            fixed (byte* p = prefix) // which the walk borrows
            {
                if (Native.cf_iter_children(&it, h, p) != 0)
                {
                    while (Native.cf_iter_next(&it) != 0)
                    {
                        names.Add(System.Text.Encoding.UTF8.GetString(it.Name, checked((int)it.NameLength)));
                    }
                }
            }
        }
        finally
        {
            if (held)
            {
                h.DangerousRelease();
            }
        }
        return names;
    }

    /// <summary>Where the key's value was set, as messages say it
    /// (<c>app.toml:3:8</c>, <c>MYAPP_PORT</c>), or null.</summary>
    public string? Where(string key)
    {
        ConfigHandle h = Live();
        bool held = false;
        try
        {
            h.DangerousAddRef(ref held);
            return Marshal.PtrToStringUTF8(Native.cf_where(h, Native.Whole(key)));
        }
        finally
        {
            if (held)
            {
                h.DangerousRelease();
            }
        }
    }

    /// <summary>Whether the key has a value.</summary>
    public bool Has(string key) => Native.cf_has(Live(), Native.Whole(key)) != 0;

    /// <summary>An integer. Throws <see cref="ConfigForgeException"/> when the
    /// key has none or holds another type.</summary>
    public long GetInt(string key)
    {
        int code = Native.cf_try_int(Live(), Native.Whole(key), out long value);
        return code == 0 ? value : throw Refused(code, key);
    }

    /// <summary>An integer, or false when the key has none.</summary>
    public bool TryGetInt(string key, out long value) =>
        Native.cf_try_int(Live(), Native.Whole(key), out value) == 0;

    /// <summary>A boolean.</summary>
    public bool GetBool(string key)
    {
        int code = Native.cf_try_bool(Live(), Native.Whole(key), out int value);
        return code == 0 ? value != 0 : throw Refused(code, key);
    }

    /// <summary>A text.</summary>
    public string GetText(string key)
    {
        ConfigHandle h = Live();
        int code = Native.cf_try_text(h, Native.Whole(key), out IntPtr text, out nuint length);
        if (code != 0)
        {
            throw Refused(code, key);
        }
        // The text lives as long as the configuration; copy it while the
        // handle is held.
        bool held = false;
        try
        {
            h.DangerousAddRef(ref held);
            return Marshal.PtrToStringUTF8(text, checked((int)length));
        }
        finally
        {
            if (held)
            {
                h.DangerousRelease();
            }
        }
    }

    /// <summary>A real. Throws <see cref="NotSupportedException"/> where the
    /// library was built without reals.</summary>
    public double GetReal(string key)
    {
        int code;
        double value;
        try
        {
            code = Native.cf_try_real(Live(), Native.Whole(key), out value);
        }
        catch (EntryPointNotFoundException e)
        {
            throw new NotSupportedException("the native library was built without reals", e);
        }
        return code == 0 ? value : throw Refused(code, key);
    }

    /// <summary>The <c>--help</c> text of the program, from its contract; with the prefix
    /// of the environment's variables each key's variable too.</summary>
    public unsafe string Usage(string program, string? environmentPrefix = null)
    {
        ConfigHandle h = Live();
        string name = Native.Whole(program);
        string? prefix = environmentPrefix is null ? null : Native.Whole(environmentPrefix);
        nuint n = Native.cf_usage(h, name, prefix, null, 0);
        byte[] buf = new byte[checked((int)n + 1)];
        fixed (byte* p = buf)
        {
            n = Native.cf_usage(h, name, prefix, p, (nuint)buf.Length);
        }
        return System.Text.Encoding.UTF8.GetString(buf, 0, (int)Math.Min(n, (nuint)buf.Length - 1));
    }

    /// <summary>Every candidate for one key, the winner, and why.</summary>
    public unsafe string Explain(string key)
    {
        ConfigHandle h = Live();
        nuint n = Native.cf_explain(h, Native.Whole(key), null, 0);
        if (n == 0)
        {
            return "";
        }
        byte[] buf = new byte[checked((int)n + 1)];
        fixed (byte* p = buf)
        {
            n = Native.cf_explain(h, Native.Whole(key), p, (nuint)buf.Length);
        }
        return System.Text.Encoding.UTF8.GetString(buf, 0, (int)Math.Min(n, (nuint)buf.Length - 1));
    }

    /// <summary><see cref="Explain"/> with every secret shown: who reads the text is the
    /// caller's to answer for.</summary>
    public unsafe string ExplainRevealed(string key)
    {
        ConfigHandle h = Live();
        nuint n = Native.cf_explain_revealed(h, Native.Whole(key), null, 0);
        if (n == 0)
        {
            return "";
        }
        byte[] buf = new byte[checked((int)n + 1)];
        fixed (byte* p = buf)
        {
            n = Native.cf_explain_revealed(h, Native.Whole(key), p, (nuint)buf.Length);
        }
        return System.Text.Encoding.UTF8.GetString(buf, 0, (int)Math.Min(n, (nuint)buf.Length - 1));
    }

    /// <summary>Frees the configuration. A second call does nothing.</summary>
    public void Dispose() => c.Dispose();
}
