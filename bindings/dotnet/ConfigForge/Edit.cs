// Create, update and delete as one change (cf_edit.h).
using System;
using System.Collections.Generic;
using System.Diagnostics.CodeAnalysis;
using System.Runtime.InteropServices;

namespace ConfigForge;

internal sealed class EditHandle : SafeHandle
{
    private readonly ConfigHandle c;
    private readonly bool held;

    // The configuration's texts, which the edit's snapshot may point into, are
    // freed with its handle: the edit holds that.
    internal EditHandle(ConfigHandle c, string target, IntPtr err) : base(IntPtr.Zero, true)
    {
        this.c = c;
        c.DangerousAddRef(ref held);
        SetHandle(Native.cf_edit_begin(c, target, err));
    }

    public override bool IsInvalid => handle == IntPtr.Zero;

    /// <summary>The edit, for the call that consumes it.</summary>
    internal IntPtr Take()
    {
        IntPtr e = handle;
        SetHandle(IntPtr.Zero);
        return e;
    }

    internal void Release()
    {
        if (held)
        {
            c.DangerousRelease();
        }
        GC.SuppressFinalize(this);
        SetHandleAsInvalid();
    }

    protected override bool ReleaseHandle()
    {
        Native.cf_edit_abort(handle);
        if (held)
        {
            c.DangerousRelease();
        }
        return true;
    }
}

/// <summary>A change to one source that can be written, gathered before anything is
/// written. One thread uses it; <see cref="Dispose"/> drops one that is not
/// committed.
/// <code>
/// using Edit e = cfg.Edit("user");
/// e.Set("pool.size", 32).Set("log.level", "debug").Unset("feature.beta");
/// e.Commit("admin, 2026-10-30: incident 42");
/// </code></summary>
public sealed class Edit : IDisposable
{
    private readonly Config config;
    private EditHandle? e;
    private readonly List<(string Key, double Value)> another = [];

    internal Edit(Config config, ConfigHandle handle, string target)
    {
        this.config = config;
        ErrorLayout.Check();
        using var err = new ErrorBuffer();
        e = new EditHandle(handle, Native.Whole(target), err.Pointer);
        if (e.IsInvalid)
        {
            e.Release();
            throw err.ToException();
        }
    }

    private IntPtr Live() =>
        (e ?? throw new InvalidOperationException("this edit was already committed or dropped")).DangerousGetHandle();

    /// <summary>Sets a key to a truth value.</summary>
    public Edit Set(string key, bool value)
    {
        _ = Native.cf_edit_set_bool(Live(), Native.Whole(key), value ? 1 : 0);
        return this;
    }

    /// <summary>Sets a key to an integer.</summary>
    public Edit Set(string key, long value)
    {
        _ = Native.cf_edit_set_int(Live(), Native.Whole(key), value);
        return this;
    }

    /// <summary>Sets a key to a number.</summary>
    public Edit Set(string key, double value)
    {
        try
        {
            _ = Native.cf_edit_set_real(Live(), Native.Whole(key), value);
        }
        catch (EntryPointNotFoundException x)
        {
            throw new NotSupportedException("the native library was built without reals", x);
        }
        return this;
    }

    /// <summary>Sets a key to a text, which the contract types as it types a
    /// file's.</summary>
    public Edit Set(string key, string value)
    {
        ArgumentNullException.ThrowIfNull(value);
        _ = Native.cf_edit_set_text(Live(), Native.Whole(key), Native.Whole(value));
        return this;
    }

    /// <summary>Deletes a key from the source, so that the next source down gives
    /// it.</summary>
    public Edit Unset(string key)
    {
        _ = Native.cf_edit_unset(Live(), Native.Whole(key));
        return this;
    }

    /// <summary>How many keys the edit changes.</summary>
    public int Count => checked((int)Native.cf_edit_count(Live()));

    /// <summary>Leaves only what changes: what the configuration already says, of the
    /// keys after the first <paramref name="first"/>, goes out of the edit again. A
    /// list needs its length, "ports.count", beside its elements.</summary>
    public Edit Changes(int first = 0)
    {
        ArgumentOutOfRangeException.ThrowIfNegative(first);
        _ = Native.cf_edit_changes(Live(), (nuint)first);
        return this;
    }

    /// <summary>The object written back, of a type that <see cref="Config.Read{T}()"/>
    /// makes: every property whose value is not as the configuration has it. A list goes
    /// whole, null unsets its key, and a dictionary loses the names that it no longer
    /// has. A property that did not change keeps the source it has. Throws
    /// <see cref="ConfigForgeException"/> for a value that cannot be written; the edit
    /// is then to be dropped.
    /// <code>
    /// using Edit e = cfg.Edit("user");
    /// e.Put(settings with { Port = 9090 }).Commit();
    /// </code></summary>
    [RequiresUnreferencedCode(Scalar.Reflects)]
    [RequiresDynamicCode(Scalar.Reflects)]
    public Edit Put<T>(T settings) where T : notnull => Put(Contract.Of(typeof(T)), settings);

    /// <summary>The same for the keys that <see cref="Builder.Define{T}(string)"/>
    /// defined under <paramref name="under"/>.</summary>
    [RequiresUnreferencedCode(Scalar.Reflects)]
    [RequiresDynamicCode(Scalar.Reflects)]
    public Edit Put<T>(T settings, string under) where T : notnull =>
        Put(Contract.Of(typeof(T), Native.Whole(under)), settings);

    [RequiresUnreferencedCode(Scalar.Reflects)]
    [RequiresDynamicCode(Scalar.Reflects)]
    private Edit Put(Contract contract, object settings)
    {
        int first = Count;
        another.Clear();
        Lists = 0;
        contract.Write(this, config, settings, []);
        _ = Changes(first);
        foreach ((string key, double value) in another)
        {
            _ = Set(key, value);
        }
        return this;
    }

    /// <summary>How many lists the value that is written is in.</summary>
    internal int Lists { get; set; }

    /// <summary>A decimal that is not the one there, and is the same double: Changes sees
    /// no change in it, so it is set after that. The elements of a list are compared as
    /// doubles, so there it is refused.</summary>
    internal void Another(string key, double value)
    {
        if (Lists > 0)
        {
            throw new FormatException("the decimal differs from the one there by less than a list's elements are compared by");
        }
        another.Add((key, value));
    }

    /// <summary>Checks the whole change and writes it, <paramref name="note"/> (who,
    /// when, why) beside each value where the source keeps one; or throws
    /// <see cref="ConfigForgeException"/> and writes nothing. The edit is spent either
    /// way.</summary>
    public void Commit(string? note = null)
    {
        _ = Live();
        if (note is not null)
        {
            note = Native.Whole(note);
        }
        EditHandle spent = e!;
        e = null;
        try
        {
            using var err = new ErrorBuffer();
            if (Native.cf_edit_commit(spent.Take(), note, err.Pointer) == 0)
            {
                throw err.ToException();
            }
        }
        finally
        {
            spent.Release();
        }
    }

    /// <summary>Drops an edit that was not committed; nothing is written.</summary>
    public void Dispose()
    {
        e?.Dispose();
        e = null;
    }
}
