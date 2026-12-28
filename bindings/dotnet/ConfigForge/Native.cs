// The C library, loaded and declared: the one file that knows P/Invoke.
//
// Found in $CONFIGFORGE_NATIVE_DIR, then in the application's directory,
// then where the runtime looks for a package's runtimes/<rid>/native/
// library. It must be a shared build (-DBUILD_SHARED_LIBS=ON). The layout
// of cf_error follows the library's own limits, read from it at load
// (cf_build_limit), so a library built with other limits is read right
// rather than refused (D-172).
using System;
using System.IO;
using System.Reflection;
using System.Runtime.InteropServices;

namespace ConfigForge;

internal static partial class Native
{
    internal const string Library = "configforge";

    // Runs before the first call into the library, which is a call on this
    // class: the resolver is in place before anything is loaded.
    static Native() =>
        NativeLibrary.SetDllImportResolver(typeof(Native).Assembly, Resolve);

    private static IntPtr Resolve(string name, Assembly assembly, DllImportSearchPath? path)
    {
        if (name != Library)
        {
            return IntPtr.Zero;
        }
        string file = OperatingSystem.IsWindows() ? "configforge.dll"
            : OperatingSystem.IsMacOS() ? "libconfigforge.dylib"
            : "libconfigforge.so";
        foreach (string? dir in new[] {
                     Environment.GetEnvironmentVariable("CONFIGFORGE_NATIVE_DIR"),
                     AppContext.BaseDirectory })
        {
            if (!string.IsNullOrEmpty(dir) &&
                NativeLibrary.TryLoad(Path.Combine(dir, file), out IntPtr h))
            {
                return h;
            }
        }
        // The runtime's own search: runtimes/<rid>/native/ in a package.
        return IntPtr.Zero;
    }

    [LibraryImport(Library)]
    internal static partial IntPtr cf_version();

    [LibraryImport(Library, StringMarshalling = StringMarshalling.Utf8)]
    internal static partial nuint cf_build_limit(string name);

    [LibraryImport(Library, StringMarshalling = StringMarshalling.Utf8)]
    internal static partial int cf_has_feature(string name);

    [LibraryImport(Library)]
    internal static partial IntPtr cf_code_name(int code);

    [LibraryImport(Library)]
    internal static partial IntPtr cf_code_description(int code);

    [LibraryImport(Library)]
    internal static partial IntPtr cf_reason_name(int reason);

    [LibraryImport(Library)]
    internal static partial void cf_error_clear(IntPtr err);

    // The builder keeps the pointers it is handed, so every text below is
    // an unmanaged copy the handle owns (Pins), not a marshalled string.
    [LibraryImport(Library)]
    internal static partial IntPtr cf_build(IntPtr allocator);

    [LibraryImport(Library)]
    internal static partial IntPtr cf_app_builder(IntPtr name, int argc, IntPtr argv);

    [LibraryImport(Library)]
    internal static partial void cf_builder_abort(IntPtr b);

    [LibraryImport(Library)]
    internal static partial IntPtr cf_builder_create(IntPtr b, IntPtr err);

    [LibraryImport(Library)]
    internal static partial int cf_builder_cli(IntPtr b, IntPtr name, int rank, int argc,
                                               IntPtr argv);

    [LibraryImport(Library)]
    internal static partial int cf_builder_env(IntPtr b, IntPtr name, int rank, IntPtr prefix,
                                               IntPtr environment);

    [LibraryImport(Library)]
    internal static partial int cf_builder_file(IntPtr b, IntPtr name, int rank, IntPtr path,
                                                IntPtr format, uint flags);

    [LibraryImport(Library)]
    internal static partial int cf_builder_app_files(IntPtr b, IntPtr name, IntPtr format);

    [LibraryImport(Library)]
    internal static unsafe partial int cf_builder_file_by(IntPtr b, IntPtr name, int rank, IntPtr key,
                                                          IntPtr pattern, NativeFileOptions* o);

    [LibraryImport(Library)]
    internal static partial int cf_builder_profiles(IntPtr b, IntPtr table, IntPtr active);

    [LibraryImport(Library)]
    internal static partial int cf_builder_decoder(IntPtr b, IntPtr name, IntPtr fn, IntPtr user, uint flags);

    [LibraryImport(Library)]
    internal static partial int cf_builder_search_up(IntPtr b, IntPtr name, int rank, IntPtr from,
                                                     IntPtr files, IntPtr roots, uint flags);

    [LibraryImport(Library)]
    internal static unsafe partial void cf_file_source_options_init_sized(NativeFileOptions* o, nuint size);

    [LibraryImport(Library)]
    internal static unsafe partial int cf_builder_file_with(IntPtr b, IntPtr name, int rank, IntPtr path,
                                                            NativeFileOptions* o);

    [LibraryImport(Library)]
    internal static partial int cf_builder_memory(IntPtr b, IntPtr name, int rank, IntPtr pairs,
                                                  nuint count);

    [LibraryImport(Library)]
    internal static partial int cf_builder_bool(IntPtr b, IntPtr key, int dflt, uint flags);

    [LibraryImport(Library)]
    internal static partial int cf_builder_int(IntPtr b, IntPtr key, long dflt, long min,
                                               long max, uint flags);

    [LibraryImport(Library)]
    internal static partial int cf_builder_text(IntPtr b, IntPtr key, IntPtr dflt, uint flags);

    // Present only where the library was built with reals (CF_WITH_REAL).
    [LibraryImport(Library)]
    internal static partial int cf_builder_real(IntPtr b, IntPtr key, double dflt, double min,
                                                double max, uint flags);

    [LibraryImport(Library)]
    internal static partial int cf_builder_schema(IntPtr b, IntPtr text, nuint n, IntPtr name);

    [LibraryImport(Library)]
    internal static partial int cf_builder_schema_file(IntPtr b, IntPtr path);

    [LibraryImport(Library)]
    internal static partial int cf_builder_env_name(IntPtr b, IntPtr key, IntPtr name);

    [LibraryImport(Library)]
    internal static partial int cf_builder_describe(IntPtr b, IntPtr table, IntPtr text);

    [LibraryImport(Library)]
    internal static partial int cf_builder_alias(IntPtr b, IntPtr key, IntPtr name);

    [LibraryImport(Library)]
    internal static partial int cf_builder_argument(IntPtr b, IntPtr key);

    [LibraryImport(Library)]
    internal static partial int cf_builder_overrides(IntPtr b, IntPtr name, int rank, IntPtr path);

    [LibraryImport(Library)]
    internal static partial int cf_builder_writable(IntPtr b, IntPtr name);

    [LibraryImport(Library, StringMarshalling = StringMarshalling.Utf8)]
    internal static partial IntPtr cf_edit_begin(ConfigHandle c, string target, IntPtr err);

    [LibraryImport(Library, StringMarshalling = StringMarshalling.Utf8)]
    internal static partial int cf_edit_set_text(IntPtr e, string key, string value);

    [LibraryImport(Library, StringMarshalling = StringMarshalling.Utf8)]
    internal static partial int cf_edit_set_int(IntPtr e, string key, long value);

    [LibraryImport(Library, StringMarshalling = StringMarshalling.Utf8)]
    internal static partial int cf_edit_set_bool(IntPtr e, string key, int value);

    [LibraryImport(Library, StringMarshalling = StringMarshalling.Utf8)]
    internal static partial int cf_edit_set_real(IntPtr e, string key, double value);

    [LibraryImport(Library, StringMarshalling = StringMarshalling.Utf8)]
    internal static partial int cf_edit_unset(IntPtr e, string key);

    [LibraryImport(Library)]
    internal static partial nuint cf_edit_count(IntPtr e);

    [LibraryImport(Library)]
    internal static partial int cf_edit_changes(IntPtr e, nuint from);

    [LibraryImport(Library, StringMarshalling = StringMarshalling.Utf8)]
    internal static partial int cf_edit_commit(IntPtr e, string? note, IntPtr err);

    [LibraryImport(Library)]
    internal static partial void cf_edit_abort(IntPtr e);

    [LibraryImport(Library)]
    internal static partial void cf_builder_unknown(IntPtr b, int policy);

    [LibraryImport(Library)]
    internal static partial int cf_builder_document_limits(IntPtr b, nuint maxDepth, nuint maxDecodeBytes);

    [LibraryImport(Library, StringMarshalling = StringMarshalling.Utf8)]
    internal static partial int cf_builder_missing(IntPtr b, string? what, int level);

    [LibraryImport(Library)]
    internal static partial int cf_builder_document_write_depth(IntPtr b, nuint maxDepth);

    [LibraryImport(Library)]
    internal static partial void cf_config_free(IntPtr c);

    [LibraryImport(Library, StringMarshalling = StringMarshalling.Utf8)]
    internal static partial int cf_has(ConfigHandle c, string key);

    [LibraryImport(Library, StringMarshalling = StringMarshalling.Utf8)]
    internal static partial int cf_try_bool(ConfigHandle c, string key, out int value);

    [LibraryImport(Library, StringMarshalling = StringMarshalling.Utf8)]
    internal static partial int cf_try_int(ConfigHandle c, string key, out long value);

    [LibraryImport(Library, StringMarshalling = StringMarshalling.Utf8)]
    internal static partial int cf_try_text(ConfigHandle c, string key, out IntPtr text,
                                            out nuint length);

    [LibraryImport(Library, StringMarshalling = StringMarshalling.Utf8)]
    internal static partial int cf_try_real(ConfigHandle c, string key, out double value);

    [LibraryImport(Library, StringMarshalling = StringMarshalling.Utf8)]
    internal static unsafe partial nuint cf_usage(ConfigHandle c, string program, string? prefix,
                                                  byte* buf, nuint cap);

    [LibraryImport(Library, StringMarshalling = StringMarshalling.Utf8)]
    internal static unsafe partial nuint cf_explain(ConfigHandle c, string key, byte* buf,
                                                    nuint cap);

    [LibraryImport(Library, StringMarshalling = StringMarshalling.Utf8)]
    internal static unsafe partial nuint cf_explain_revealed(ConfigHandle c, string key, byte* buf,
                                                             nuint cap);

    [LibraryImport(Library)]
    internal static partial int cf_builder_define(IntPtr b, IntPtr def);

    [LibraryImport(Library)]
    internal static partial IntPtr cf_unit_duration_get();

    [LibraryImport(Library, StringMarshalling = StringMarshalling.Utf8)]
    internal static partial IntPtr cf_where(ConfigHandle c, string key);

    [LibraryImport(Library)]
    internal static unsafe partial int cf_iter_keys(NativeIter* it, ConfigHandle c, IntPtr prefix);

    [LibraryImport(Library)]
    internal static unsafe partial int cf_iter_children(NativeIter* it, ConfigHandle c, byte* prefix);

    [LibraryImport(Library)]
    internal static unsafe partial int cf_iter_next(NativeIter* it);

    [LibraryImport(Library)]
    internal static partial IntPtr cf_defs(ConfigHandle c);

    [LibraryImport(Library)]
    internal static unsafe partial NativeDefHead* cf_defset_find(IntPtr defs, byte* key, nuint length);

    [LibraryImport(Library)]
    internal static unsafe partial void cf_number_options_init(NativeNumbers* o);

    [LibraryImport(Library)]
    internal static unsafe partial int cf_builder_numbers(IntPtr b, NativeNumbers* o);

    [LibraryImport(Library, StringMarshalling = StringMarshalling.Utf8)]
    internal static partial IntPtr cf_get_number_text(ConfigHandle c, string key, IntPtr length);

    [LibraryImport(Library)]
    internal static unsafe partial IntPtr cf_defset_list(IntPtr defs, byte* key, nuint length);

    internal static string Text(IntPtr p) => Marshal.PtrToStringUTF8(p) ?? "";

    /// <summary><paramref name="s"/> itself. A C text ends at its first NUL,
    /// so one that holds a NUL is refused here and never cut short.</summary>
    internal static string Whole(string s) =>
        s.Contains('\0')
            ? throw new ArgumentException("configforge: a text holds a NUL character")
            : s;
}

/// <summary>Where each member of a cf_error is, from the library's own
/// limits. The struct ends at <c>reason</c>, as the Python binding's does:
/// its <c>size</c> does not reach the blocks for long texts (D-176), so
/// every text stays in the inline store, cut at the store's size, and the
/// error never owns memory.</summary>
internal static class ErrorLayout
{
    private static readonly object Gate = new();
    private static string? refusal;
    private static bool checkedOnce;

    internal static int Code { get; private set; }
    internal static int Key { get; private set; }
    internal static int Source { get; private set; }
    internal static int Message { get; private set; }
    internal static int Line { get; private set; }
    internal static int Column { get; private set; }
    internal static int Reason { get; private set; }
    internal static int Size { get; private set; }

    /// <summary>Reads the library's limits once; throws, every time, if the
    /// library cannot be used from .NET.</summary>
    internal static void Check()
    {
        lock (Gate)
        {
            if (!checkedOnce)
            {
                refusal = Measure();
                checkedOnce = true;
            }
        }
        if (refusal is not null)
        {
            throw new ConfigForgeException(refusal);
        }
    }

    private static string? Measure()
    {
        int p = IntPtr.Size; // a pointer and a size_t alike
        long keyMax = (long)Native.cf_build_limit("key");
        long sourceMax = (long)Native.cf_build_limit("source");
        long messageMax = (long)Native.cf_build_limit("message");
        if (keyMax <= 0 || sourceMax <= 0 || messageMax <= 0 ||
            keyMax + sourceMax + messageMax > 1 << 24)
        {
            return $"native library built with other limits: key {keyMax}, " +
                   $"source {sourceMax}, message {messageMax}";
        }
        // A single-threaded build has no atomics, and .NET threads call the
        // library at once.
        if (Native.cf_has_feature("single-threaded") != 0)
        {
            return "native library built CF_SINGLE_THREADED, and .NET threads call it at once";
        }
        Code = p;
        Key = Align(Code + sizeof(int), p);
        Source = Key + p;
        Message = Source + p;
        int where = Align(Message + p + (int)(keyMax + sourceMax + messageMax), p);
        Line = where + p;
        Column = Line + sizeof(uint);
        Reason = Column + sizeof(uint);
        Size = Align(Reason + sizeof(int), p);
        return null;
    }

    private static int Align(int n, int a) => (n + a - 1) / a * a;
}

/// <summary>An error the library fills: unmanaged, zeroed, its size set.</summary>
internal sealed unsafe class ErrorBuffer : IDisposable
{
    internal readonly IntPtr Pointer;

    internal ErrorBuffer()
    {
        Pointer = (IntPtr)NativeMemory.AllocZeroed((nuint)ErrorLayout.Size);
        Marshal.WriteIntPtr(Pointer, 0, (IntPtr)ErrorLayout.Size);
    }

    internal ConfigForgeException ToException()
    {
        int code = Marshal.ReadInt32(Pointer, ErrorLayout.Code);
        int reason = Marshal.ReadInt32(Pointer, ErrorLayout.Reason);
        return new ConfigForgeException(
            code,
            Native.Text(Native.cf_code_name(code)),
            Native.Text(Marshal.ReadIntPtr(Pointer, ErrorLayout.Key)),
            Native.Text(Marshal.ReadIntPtr(Pointer, ErrorLayout.Source)),
            Native.Text(Marshal.ReadIntPtr(Pointer, ErrorLayout.Message)),
            reason != 0 ? Native.Text(Native.cf_reason_name(reason)) : "",
            (int)(uint)Marshal.ReadInt32(Pointer, ErrorLayout.Line),
            (int)(uint)Marshal.ReadInt32(Pointer, ErrorLayout.Column));
    }

    public void Dispose()
    {
        Native.cf_error_clear(Pointer);
        NativeMemory.Free((void*)Pointer);
    }
}

/// <summary>cf_value: a type, then a union of the values.</summary>
[StructLayout(LayoutKind.Sequential)]
internal struct NativeValue
{
    internal const int Bool = 1, Int = 2, Real = 3, Text = 4;

    internal int Type;
    internal NativeUnion U;
}

[StructLayout(LayoutKind.Explicit)]
internal struct NativeUnion
{
    [FieldOffset(0)] internal int B;
    [FieldOffset(0)] internal long I;
    [FieldOffset(0)] internal double R;
    [FieldOffset(0)] internal NativeText T;
}

[StructLayout(LayoutKind.Sequential)]
internal struct NativeText
{
    internal IntPtr Pointer;
    internal nuint Length;
}

/// <summary>cf_def up to its integer range. The ends of a real range follow
/// where the library has reals, then <see cref="NativeDefTail"/>.</summary>
[StructLayout(LayoutKind.Sequential)]
internal struct NativeDefHead
{
    internal nuint Size;
    internal int Type;
    internal IntPtr Key;
    internal uint Flags;
    internal int OnInvalid;
    internal IntPtr Description;
    internal IntPtr ReplacedBy;
    internal int HasDefault;
    internal NativeValue Default;
    internal int HasRange;
    internal long Low;
    internal long High;
}

/// <summary>cf_file_source_options.</summary>
[StructLayout(LayoutKind.Sequential)]
internal struct NativeFileOptions
{
    internal nuint Size;
    internal IntPtr Format;
    internal uint Flags;
    internal uint Extensions;
    internal nuint MaxDepth;
    internal IntPtr Root;
    internal IntPtr Loader;
    internal nuint ExprMaxOps;
    internal int Writable;
    internal IntPtr Lock;
    internal CULong WaitMs;
    internal uint WriteAttempts;
    internal uint ReadAttempts;
    internal IntPtr Part;
    internal IntPtr Under;
}

/// <summary>cf_number_options.</summary>
[StructLayout(LayoutKind.Sequential)]
internal struct NativeNumbers
{
    internal nuint Size;
    internal int KeepText;
    internal int Underflow;
    internal int NonFinite;
    internal int Overflow;
}

/// <summary>The rest of cf_def as 2.8 has it.</summary>
[StructLayout(LayoutKind.Sequential)]
internal struct NativeDefTail
{
    internal nuint MinLength;
    internal nuint MaxLength;
    internal IntPtr Allowed;
    internal IntPtr Aliases;
    internal IntPtr Policy;
    internal int ListMode;
    internal byte ListSeparator;
    internal IntPtr ListDefaults;
    internal nuint ListDefaultCount;
    internal IntPtr Unit;
    internal IntPtr Migrate;
    internal IntPtr MigrateUser;
    internal IntPtr MigrateFromKey;
    internal IntPtr MigrateFrom;
    internal IntPtr MigrateFromUser;
    internal IntPtr Check;
    internal IntPtr CheckUser;
    internal int Format;
    internal long Step;
}

/// <summary>cf_iter, which the caller allocates.</summary>
[StructLayout(LayoutKind.Sequential)]
internal unsafe struct NativeIter
{
    internal IntPtr Config;
    internal IntPtr Prefix;
    internal nuint PrefixLength;
    internal nuint Position;
    internal int Children;
    internal byte* Key;
    internal nuint KeyLength;
    internal byte* Name;
    internal nuint NameLength;
    internal NativeValue* Value;
    internal IntPtr Reserved0, Reserved1, Reserved2, Reserved3;
}

/// <summary>What the C side borrows - texts, argv, pair arrays - kept until
/// the configuration that may point into it is freed.</summary>
/// <summary>cf_decode_fn.</summary>
[UnmanagedFunctionPointer(CallingConvention.Cdecl)]
internal unsafe delegate int NativeDecode(byte* text, nuint n, byte* made, nuint cap,
                                          nuint* need, IntPtr user, byte* why, nuint whycap);

internal sealed class Pins
{
    private readonly System.Collections.Generic.List<IntPtr> items = new();
    private readonly System.Collections.Generic.List<Delegate> calls = new();

    /// <summary>A function the library calls, kept from the collector.</summary>
    internal IntPtr Call(NativeDecode call)
    {
        calls.Add(call);
        return Marshal.GetFunctionPointerForDelegate(call);
    }

    internal IntPtr Text(string? s)
    {
        if (s is null)
        {
            return IntPtr.Zero;
        }
        IntPtr p = Marshal.StringToCoTaskMemUTF8(Native.Whole(s));
        items.Add(p);
        return p;
    }

    /// <summary>An array of pointers, NULL after the last.</summary>
    internal IntPtr Array(System.Collections.Generic.IReadOnlyList<IntPtr> values)
    {
        IntPtr a = Marshal.AllocCoTaskMem(IntPtr.Size * (values.Count + 1));
        items.Add(a);
        for (int i = 0; i < values.Count; ++i)
        {
            Marshal.WriteIntPtr(a, i * IntPtr.Size, values[i]);
        }
        Marshal.WriteIntPtr(a, values.Count * IntPtr.Size, IntPtr.Zero);
        return a;
    }

    /// <summary>Zeroed room of <paramref name="size"/> bytes.</summary>
    internal unsafe IntPtr Room(int size)
    {
        IntPtr p = Marshal.AllocCoTaskMem(size);
        items.Add(p);
        new Span<byte>((void*)p, size).Clear();
        return p;
    }

    /// <summary>Takes over another set's items.</summary>
    internal void Adopt(Pins other)
    {
        items.AddRange(other.items);
        other.items.Clear();
        calls.AddRange(other.calls);
        other.calls.Clear();
    }

    /// <summary>A new set holding these items; this one is left empty.</summary>
    internal Pins Release()
    {
        var moved = new Pins();
        moved.Adopt(this);
        return moved;
    }

    internal void Free()
    {
        foreach (IntPtr p in items)
        {
            Marshal.FreeCoTaskMem(p);
        }
        items.Clear();
        calls.Clear();
    }
}

internal sealed class BuilderHandle : SafeHandle
{
    internal readonly Pins Pins = new();

    internal BuilderHandle(IntPtr raw) : base(IntPtr.Zero, true) => SetHandle(raw);

    public override bool IsInvalid => handle == IntPtr.Zero;

    /// <summary>The native builder, handed over: cf_builder_create consumes it
    /// whatever it returns, so this handle will not abort it.</summary>
    internal IntPtr Take()
    {
        IntPtr raw = handle;
        SetHandleAsInvalid();
        return raw;
    }

    protected override bool ReleaseHandle()
    {
        Native.cf_builder_abort(handle);
        Pins.Free();
        return true;
    }
}

internal sealed class ConfigHandle : SafeHandle
{
    private readonly Pins pins;

    internal ConfigHandle(IntPtr raw, Pins pins) : base(IntPtr.Zero, true)
    {
        this.pins = pins;
        SetHandle(raw);
    }

    // For the marshaller, which never makes one.
    public ConfigHandle() : base(IntPtr.Zero, true) => pins = new Pins();

    public override bool IsInvalid => handle == IntPtr.Zero;

    protected override bool ReleaseHandle()
    {
        Native.cf_config_free(handle);
        pins.Free();
        return true;
    }
}
