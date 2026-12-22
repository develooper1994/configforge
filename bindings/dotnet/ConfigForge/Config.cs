// A resolved configuration: read, never changed.
using System;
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

    private static ConfigForgeException Refused(int code, string key) =>
        new(code, Native.Text(Native.cf_code_name(code)), key, "",
            $"{key}: {Native.Text(Native.cf_code_description(code))}", "", 0, 0);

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

    /// <summary>Frees the configuration. A second call does nothing.</summary>
    public void Dispose() => c.Dispose();
}
