// A program's own type as its contract (D-256): Config.Load<T>, Builder.Define<T>
// and Config.Read<T>, with Config.Get<T> for one value. The library checks and
// resolves; this file turns a type into definitions and values into the type.
using System;
using System.Collections;
using System.Collections.Concurrent;
using System.Collections.Generic;
using System.ComponentModel;
using System.ComponentModel.DataAnnotations;
using System.Diagnostics.CodeAnalysis;
using System.Globalization;
using System.Linq;
using System.Reflection;
using System.Runtime.CompilerServices;
using System.Runtime.InteropServices;
using System.Runtime.Serialization;
using System.Text;

namespace ConfigForge;

/// <summary>The key of a property, within its section, where it is not the
/// property's name in lower case with underscores.</summary>
[AttributeUsage(AttributeTargets.Property | AttributeTargets.Parameter)]
public sealed class ConfigKeyAttribute(string name) : Attribute
{
    /// <summary>The key.</summary>
    public string Name { get; } = name;
}

/// <summary>A value no message, report or explanation shows.</summary>
[AttributeUsage(AttributeTargets.Property | AttributeTargets.Parameter)]
public sealed class SecretAttribute : Attribute
{
}

/// <summary>A value whose change takes a restart.</summary>
[AttributeUsage(AttributeTargets.Property | AttributeTargets.Parameter)]
public sealed class RestartAttribute : Attribute
{
}

/// <summary>A path: a relative one in a file is relative to that file, and is read
/// with the file's directory in front.</summary>
[AttributeUsage(AttributeTargets.Property | AttributeTargets.Parameter)]
public sealed class FileRelativeAttribute : Attribute
{
}

/// <summary>What a text has to be, by the rules JSON Schema's <c>format</c> points
/// to.</summary>
public enum TextFormat
{
    /// <summary>192.0.2.1</summary>
    IPv4 = 1,

    /// <summary>2001:db8::1, without a zone</summary>
    IPv6 = 2,

    /// <summary>A name of RFC 1123, without a dot at its end.</summary>
    Hostname = 3,

    /// <summary>A URI of RFC 3986, with its scheme.</summary>
    Uri = 4,

    /// <summary>A UUID of any version.</summary>
    Uuid = 5,

    /// <summary>2026-12-25</summary>
    Date = 6,

    /// <summary>2026-12-25T10:00:00Z</summary>
    DateTime = 7,
}

/// <summary>What a string, or each of a list of them, has to be. It is a check:
/// the value stays the text that was written.</summary>
[AttributeUsage(AttributeTargets.Property | AttributeTargets.Parameter)]
public sealed class FormatAttribute(TextFormat format) : Attribute
{
    /// <summary>The format.</summary>
    public TextFormat Format { get; } = format;
}

/// <summary>What a whole number, or each of a list of them, is a multiple of.</summary>
/// <param name="by">1 or more.</param>
[AttributeUsage(AttributeTargets.Property | AttributeTargets.Parameter)]
public sealed class StepAttribute(long by) : Attribute
{
    /// <summary>The step.</summary>
    public long By { get; } = by;
}

/// <summary>One more option of the command line, without its dashes: <c>[Alias("p")]</c>
/// is <c>-p</c>.</summary>
[AttributeUsage(AttributeTargets.Property | AttributeTargets.Parameter, AllowMultiple = true)]
public sealed class AliasAttribute(string name) : Attribute
{
    /// <summary>The option.</summary>
    public string Name { get; } = name;
}

/// <summary>The next argument without a dash gives the value; a list takes all that are
/// left.</summary>
[AttributeUsage(AttributeTargets.Property | AttributeTargets.Parameter)]
public sealed class ArgumentAttribute : Attribute
{
}

/// <summary>An int: each time its option stands on the command line adds one, so
/// <c>-vvv</c> is 3.</summary>
[AttributeUsage(AttributeTargets.Property | AttributeTargets.Parameter)]
public sealed class CountedAttribute : Attribute
{
}

/// <summary>A text with <c>[AllowedValues]</c>, or an enum: the program's command, the
/// first argument without a dash; <c>serve.port</c> is <c>--port</c> behind
/// <c>serve</c>.</summary>
[AttributeUsage(AttributeTargets.Property | AttributeTargets.Parameter)]
public sealed class CommandAttribute : Attribute
{
}

/// <summary>In no usage, sample or completion; read like any other key.</summary>
[AttributeUsage(AttributeTargets.Property | AttributeTargets.Parameter)]
public sealed class HiddenAttribute : Attribute
{
}

/// <summary>A list has no value twice.</summary>
[AttributeUsage(AttributeTargets.Property | AttributeTargets.Parameter)]
public sealed class UniqueAttribute : Attribute
{
}

internal enum Kind
{
    Bool,
    Integer,
    Real,
    Duration,
    Text,
    Enumeration,
    Made, // from a text, by the type's Parse
}

/// <summary>What one type of value is to the contract, and how it is read.</summary>
internal sealed class Scalar
{
    internal const string Reflects =
        "The type's properties are read by reflection; keep them, and those of the types they have, when trimming.";

    internal required Type Type { get; init; }
    internal required Kind Kind { get; init; }
    internal IReadOnlyList<(string Text, object Value)> Names { get; init; } = [];
    private MethodInfo? parse;
    private bool parseTakesProvider;

    internal int NativeType => Kind switch
    {
        Kind.Bool => NativeValue.Bool,
        Kind.Integer or Kind.Duration => NativeValue.Int,
        Kind.Real => NativeValue.Real,
        _ => NativeValue.Text,
    };

    /// <summary>The scalar that <paramref name="t"/> is, or null.</summary>
    [RequiresUnreferencedCode(Reflects)]
    internal static Scalar? Of(Type t)
    {
        if (t.IsEnum)
        {
            return new Scalar { Type = t, Kind = Kind.Enumeration, Names = NamesOf(t) };
        }
        switch (Type.GetTypeCode(t))
        {
            case TypeCode.Boolean:
                return new Scalar { Type = t, Kind = Kind.Bool };
            case TypeCode.SByte or TypeCode.Byte or TypeCode.Int16 or TypeCode.UInt16
                or TypeCode.Int32 or TypeCode.UInt32 or TypeCode.Int64 or TypeCode.UInt64:
                return new Scalar { Type = t, Kind = Kind.Integer };
            case TypeCode.Single or TypeCode.Double or TypeCode.Decimal:
                return new Scalar { Type = t, Kind = Kind.Real };
            case TypeCode.String:
                return new Scalar { Type = t, Kind = Kind.Text };
            default:
                break;
        }
        if (t == typeof(TimeSpan))
        {
            return new Scalar { Type = t, Kind = Kind.Duration };
        }
        if (t == typeof(Uri))
        {
            return new Scalar { Type = t, Kind = Kind.Made };
        }
        const BindingFlags Static = BindingFlags.Public | BindingFlags.Static;
        MethodInfo? with = t.GetMethod("Parse", Static, [typeof(string), typeof(IFormatProvider)]);
        MethodInfo? found = with ?? t.GetMethod("Parse", Static, [typeof(string)]);
        return found is not null && found.ReturnType == t
            ? new Scalar { Type = t, Kind = Kind.Made, parse = found, parseTakesProvider = with is not null }
            : null;
    }

    [RequiresUnreferencedCode(Reflects)]
    private static List<(string, object)> NamesOf(Type t)
    {
        var names = new List<(string, object)>();
        foreach (FieldInfo f in t.GetFields(BindingFlags.Public | BindingFlags.Static))
        {
            string text = f.GetCustomAttribute<EnumMemberAttribute>()?.Value ?? KeyName(f.Name);
            names.Add((text, f.GetValue(null)!));
        }
        return names;
    }

    /// <summary>ServerPort is server_port, and HTTPPort http_port.</summary>
    internal static string KeyName(string name)
    {
        var s = new StringBuilder();
        for (int i = 0; i < name.Length; ++i)
        {
            char c = name[i];
            if (char.IsUpper(c) && i > 0 && name[i - 1] != '_' &&
                (!char.IsUpper(name[i - 1]) || (i + 1 < name.Length && char.IsLower(name[i + 1]))))
            {
                s.Append('_');
            }
            s.Append(char.ToLowerInvariant(c));
        }
        return s.ToString();
    }

    /// <summary>A default or the end of a range as the contract has it.</summary>
    internal object Store(object v)
    {
        switch (Kind)
        {
            case Kind.Bool:
                return (bool)v;
            case Kind.Integer:
                return v is ulong u && u > long.MaxValue
                    ? throw new OverflowException($"{u} is above the greatest integer there is")
                    : Convert.ToInt64(v, CultureInfo.InvariantCulture);
            case Kind.Real:
                return Convert.ToDouble(v, CultureInfo.InvariantCulture);
            case Kind.Duration:
                TimeSpan d = v is string text ? TimeSpan.Parse(text, CultureInfo.InvariantCulture) : (TimeSpan)v;
                return d.Ticks % TimeSpan.TicksPerMillisecond == 0
                    ? d.Ticks / TimeSpan.TicksPerMillisecond
                    : throw new FormatException($"{d} is not a whole number of milliseconds");
            case Kind.Enumeration:
                foreach ((string name, object value) in Names)
                {
                    if (value.Equals(v))
                    {
                        return name;
                    }
                }
                throw new FormatException($"{v} is not among its values");
            default:
                return v switch
                {
                    string s => s,
                    DateTime or DateTimeOffset or DateOnly or TimeOnly =>
                        ((IFormattable)v).ToString("O", CultureInfo.InvariantCulture),
                    IFormattable f => f.ToString(null, CultureInfo.InvariantCulture),
                    _ => v.ToString() ?? "",
                };
        }
    }

    internal static ConfigForgeException Unwritten(string key, string why)
    {
        const int Convert = 3; // CF_E_CONVERT
        return new(Convert, Native.Text(Native.cf_code_name(Convert)), key, "", $"{key}: {why}", "", 0, 0);
    }

    /// <summary>The value into the edit; <paramref name="initial"/> is the key's
    /// default, as for Read.</summary>
    internal Edit Write(Edit e, Config c, string key, object value, object? initial)
    {
        object v;
        try
        {
            v = Kind == Kind.Real ? Number(c, key, value, initial) : Store(value);
            if (v is double same && value is decimal exact && c.Has(key) && c.GetReal(key) == same &&
                !exact.Equals(Exact(c, key, initial)))
            {
                e.Another(key, same);
            }
        }
        catch (Exception x) when (x is FormatException or OverflowException or InvalidCastException)
        {
            throw Unwritten(key, x.Message);
        }
        return v switch
        {
            bool b => e.Set(key, b),
            long i => e.Set(key, i),
            double r => e.Set(key, r),
            _ => ((string)v).Contains('\0', StringComparison.Ordinal)
                ? throw Unwritten(key, "the text has a NUL character in it")
                : e.Set(key, (string)v),
        };
    }

    // The double that the configuration has when it reads as this value, and else the
    // one with the value's digits: 0.1f is 0.1 and not 0.100000001490116.
    private double Number(Config c, string key, object value, object? initial)
    {
        if (value is double d)
        {
            return d;
        }
        if (c.Has(key))
        {
            double has = c.GetReal(key);
            if (value.Equals(Type == typeof(decimal) ? Exact(c, key, initial) : Convert.ChangeType(has, Type, CultureInfo.InvariantCulture)))
            {
                return has;
            }
        }
        double r = double.Parse(((IFormattable)value).ToString(value is float ? "R" : null, CultureInfo.InvariantCulture),
                                CultureInfo.InvariantCulture);
        return value is not decimal exact ||
               (decimal.TryParse(r.ToString("R", CultureInfo.InvariantCulture), NumberStyles.Float,
                                 CultureInfo.InvariantCulture, out decimal back) && back == exact)
            ? r
            : throw new FormatException($"{exact} has more digits than are written");
    }

    internal object Make(string text)
    {
        if (Type == typeof(Uri))
        {
            return new Uri(text, UriKind.RelativeOrAbsolute);
        }
        try
        {
            return parse!.Invoke(null, parseTakesProvider ? [text, CultureInfo.InvariantCulture] : [text])!;
        }
        catch (TargetInvocationException e) when (e.InnerException is not null)
        {
            throw new FormatException(e.InnerException.Message, e.InnerException);
        }
    }

    /// <summary>The key's value. False when it has none. <paramref name="initial"/> is
    /// its default, of which the contract has what a double holds.</summary>
    internal bool Read(Config c, string key, bool secret, object? initial, out object? value)
    {
        value = null;
        if (!c.Has(key))
        {
            return false;
        }
        switch (Kind)
        {
            case Kind.Bool:
                value = c.GetBool(key);
                return true;
            case Kind.Text:
                value = c.GetText(key);
                return true;
            case Kind.Integer:
                value = Convert_(c, key, secret, () => Convert.ChangeType(c.GetInt(key), Type, CultureInfo.InvariantCulture));
                return true;
            case Kind.Duration:
                value = Convert_(c, key, secret, () => TimeSpan.FromTicks(checked(c.GetInt(key) * TimeSpan.TicksPerMillisecond)));
                return true;
            case Kind.Real:
                value = Convert_(c, key, secret, () => Type == typeof(decimal)
                    ? Exact(c, key, initial)
                    : Narrow(c.GetReal(key)));
                return true;
            case Kind.Enumeration:
                value = Convert_(c, key, secret, () => Named(c.GetText(key)));
                return true;
            default:
                value = Convert_(c, key, secret, () => Make(c.GetText(key)));
                return true;
        }
    }

    // A decimal has more digits than a double: they are in the document's text.
    private static object Exact(Config c, string key, object? initial)
    {
        double r = c.GetReal(key);
        if (initial is decimal d && Convert.ToDouble(d) == r && c.Where(key) == "default")
        {
            return d;
        }
        const NumberStyles style = NumberStyles.Float;
        string? text = c.NumberText(key)?.Replace("_", "", StringComparison.Ordinal);
        return decimal.TryParse(text, style, CultureInfo.InvariantCulture, out decimal exact)
            ? exact
            : decimal.Parse(r.ToString("R", CultureInfo.InvariantCulture), style, CultureInfo.InvariantCulture);
    }

    private object Narrow(double r)
    {
        object v = Convert.ChangeType(r, Type, CultureInfo.InvariantCulture);
        return v is float f && float.IsInfinity(f) && !double.IsInfinity(r)
            ? throw new OverflowException("the value is outside its type's range")
            : v;
    }

    private object Named(string text)
    {
        foreach ((string name, object value) in Names)
        {
            if (name == text)
            {
                return value;
            }
        }
        throw new FormatException($"\"{text}\" is none of its values");
    }

    // What a type's own conversion throws is the refusal, with the key and the
    // place; a secret's says nothing of the value.
    private static object Convert_(Config c, string key, bool secret, Func<object> f)
    {
        try
        {
            return f();
        }
        catch (Exception e) when (e is not ConfigForgeException and not ObjectDisposedException)
        {
            string place = c.Where(key) ?? "";
            string why = secret ? "the value is not of its type" : e.Message;
            const int Convert = 3; // CF_E_CONVERT
            throw new ConfigForgeException(Convert, Native.Text(Native.cf_code_name(Convert)), key, place,
                                           (place.Length > 0 ? place + ": " : "") + key + ": " + why, "", 0, 0);
        }
    }
}

/// <summary>One key of a contract: a scalar or a list of them.</summary>
internal sealed class Setting
{
    internal required string Key { get; init; }
    internal required Scalar Item { get; init; }
    internal required Type Declared { get; init; }
    internal bool List { get; init; }
    internal bool Required { get; init; }
    internal object? Default { get; init; } // of the declared type; null is none
    internal bool Empty { get; init; } // of a list of tables: an absent one is empty, not null
    internal bool Secret { get; init; }
    internal bool Restart { get; init; }
    internal bool FileRelative { get; init; }
    internal bool Counted { get; init; }
    internal bool Hidden { get; init; }
    internal bool Nullable { get; init; }
    internal bool Command { get; init; }
    internal bool Argument { get; init; }
    internal string[] Aliases { get; init; } = [];
    internal string? Description { get; init; }
    internal object[]? Allowed { get; init; }
    internal TextFormat? Format { get; init; }
    internal long? Step { get; init; }
    internal bool Unique { get; init; }
    internal object? Low { get; init; }
    internal object? High { get; init; }
    internal int MinLength { get; init; }
    internal int MaxLength { get; init; }

    /// <summary>The value for the member, null when the key has none.</summary>
    [RequiresUnreferencedCode(Scalar.Reflects)]
    [RequiresDynamicCode(Scalar.Reflects)]
    internal object? Read(Config c, IReadOnlyList<string> at)
    {
        string key = KeyAt(at);
        if (!List)
        {
            return Item.Read(c, key, Secret, Default, out object? v) ? v : null;
        }
        if (!c.TryGetInt(key + ".count", out long n))
        {
            return null;
        }
        var array = Array.CreateInstance(Item.Type, checked((int)n));
        object[] own = Default is IEnumerable all ? all.Cast<object>().ToArray() : [];
        for (int i = 0; i < array.Length; ++i)
        {
            string one = key + "." + i.ToString(CultureInfo.InvariantCulture);
            if (!Item.Read(c, one, Secret, i < own.Length ? own[i] : null, out object? v))
            {
                throw Config.Refused(1, one); // CF_E_KEY
            }
            array.SetValue(v, i);
        }
        return Collection(array);
    }

    /// <summary>The array as the declared type, which one may be made into.</summary>
    [RequiresUnreferencedCode(Scalar.Reflects)]
    internal object? Collection(Array array) =>
        Declared.IsAssignableFrom(array.GetType()) ? array : Activator.CreateInstance(Declared, array);

    /// <summary>The key in the tables whose places in their lists and names in their
    /// maps are <paramref name="at"/>: "server.*.port" is server.1.port at 1.</summary>
    internal string KeyAt(IReadOnlyList<string> at) => KeyAt(Key, at);

    internal static string KeyAt(string key, IReadOnlyList<string> at)
    {
        if (at.Count == 0)
        {
            return key;
        }
        int n = 0;
        return string.Join('.', key.Split('.').Select(
            part => part is "*" or Contract.Named ? at[n++] : part));
    }

    internal unsafe void Define(IntPtr builder, Pins pins)
    {
        bool real = Native.cf_has_feature("real") != 0;
        if (Item.Kind == Kind.Real && !real)
        {
            throw new NotSupportedException("the native library was built without reals");
        }
        int ends = real ? 2 * sizeof(double) : 0;
        int size = sizeof(NativeDefHead) + ends + sizeof(NativeDefTail);
        size = (size + 7) / 8 * 8;
        IntPtr room = pins.Room(size);
        var d = (NativeDefHead*)room;
        double* r = (double*)(d + 1);
        var tail = (NativeDefTail*)((byte*)(d + 1) + ends);

        d->Size = (nuint)size;
        d->Type = Item.NativeType;
        d->Key = pins.Text(Key);
        d->Description = pins.Text(Description);
        d->Flags = (Required ? (uint)DefineFlags.Required : 0) | (Secret ? (uint)DefineFlags.Sensitive : 0) |
                   (Restart ? (uint)DefineFlags.Restart : 0) |
                   (FileRelative ? (uint)DefineFlags.FileRelative : 0) |
                   (Counted ? (uint)DefineFlags.Counted : 0) |
                   (Hidden ? (uint)DefineFlags.Hidden : 0) |
                   (Nullable ? (uint)DefineFlags.Nullable : 0) |
                   (Command ? (uint)DefineFlags.Command : 0) |
                   (Unique ? (uint)DefineFlags.Unique : 0);
        tail->MinLength = (nuint)MinLength;
        tail->MaxLength = (nuint)MaxLength;
        tail->Format = (int)(Format ?? 0);
        tail->Step = Step ?? 0;
        if (Item.Kind == Kind.Duration)
        {
            tail->Unit = Native.cf_unit_duration_get();
        }
        Range(d, real ? r : null);
        string[]? texts = Item.Kind == Kind.Enumeration ? Item.Names.Select(n => n.Text).ToArray()
            : Allowed?.Select(a => (string)Item.Store(a)).ToArray();
        if (texts is not null)
        {
            tail->Allowed = pins.Array(texts.Select(pins.Text).ToList());
        }
        if (List)
        {
            tail->ListMode = 1; // CF_LIST_REPLACE
            tail->ListSeparator = (byte)',';
            if (Default is IEnumerable all)
            {
                object[] items = all.Cast<object>().ToArray();
                d->HasDefault = 1;
                tail->ListDefaultCount = (nuint)items.Length;
                if (items.Length > 0)
                {
                    tail->ListDefaults = pins.Room(items.Length * sizeof(NativeValue));
                    for (int i = 0; i < items.Length; ++i)
                    {
                        Store((NativeValue*)tail->ListDefaults + i, items[i], pins);
                    }
                }
            }
        }
        else if (Default is not null)
        {
            d->HasDefault = 1;
            Store(&d->Default, Default, pins);
        }
        _ = Native.cf_builder_define(builder, room);
        foreach (string name in Aliases)
        {
            _ = Native.cf_builder_alias(builder, pins.Text(Key), pins.Text(name));
        }
        if (Argument)
        {
            _ = Native.cf_builder_argument(builder, pins.Text(Key));
        }
    }

    private unsafe void Range(NativeDefHead* d, double* r)
    {
        if (Item.Kind == Kind.Integer)
        {
            (d->Low, d->High) = Ends(Item.Type);
            if (Low is not null && High is not null)
            {
                long lo = (long)Item.Store(Low), hi = (long)Item.Store(High);
                if (lo < d->Low || hi > d->High)
                {
                    throw new OverflowException($"its range is wider than its type, {Item.Type.Name}");
                }
                (d->Low, d->High) = (lo, hi);
            }
            d->HasRange = 1;
        }
        else if (Item.Kind == Kind.Duration)
        {
            d->HasRange = 1;
            d->Low = Low is null ? 0 : (long)Item.Store(Low);
            d->High = High is null ? TimeSpan.MaxValue.Ticks / TimeSpan.TicksPerMillisecond : (long)Item.Store(High);
        }
        else if (Low is not null && High is not null && r != null && Item.Kind == Kind.Real)
        {
            d->HasRange = 1;
            r[0] = (double)Item.Store(Low);
            r[1] = (double)Item.Store(High);
        }
        else if (Low is not null)
        {
            throw new FormatException("its type has no range");
        }
    }

    private static (long, long) Ends(Type t) => Type.GetTypeCode(t) switch
    {
        TypeCode.SByte => (sbyte.MinValue, sbyte.MaxValue),
        TypeCode.Byte => (byte.MinValue, byte.MaxValue),
        TypeCode.Int16 => (short.MinValue, short.MaxValue),
        TypeCode.UInt16 => (ushort.MinValue, ushort.MaxValue),
        TypeCode.Int32 => (int.MinValue, int.MaxValue),
        TypeCode.UInt32 => (uint.MinValue, uint.MaxValue),
        TypeCode.UInt64 => (0, long.MaxValue),
        _ => (long.MinValue, long.MaxValue),
    };

    private unsafe void Store(NativeValue* to, object value, Pins pins)
    {
        object v = Item.Store(value);
        to->Type = Item.NativeType;
        switch (v)
        {
            case bool b:
                to->U.B = b ? 1 : 0;
                break;
            case long i:
                to->U.I = i;
                break;
            case double r:
                to->U.R = r;
                break;
            default:
                string s = (string)v;
                to->U.T.Pointer = pins.Text(s);
                to->U.T.Length = (nuint)Encoding.UTF8.GetByteCount(s);
                break;
        }
    }
}

/// <summary>A type as a contract: its keys, and how its value is made.</summary>
[RequiresUnreferencedCode(Scalar.Reflects)]
[RequiresDynamicCode(Scalar.Reflects)]
internal sealed class Contract
{
    private sealed class Member
    {
        internal PropertyInfo? Property;
        internal ParameterInfo? Parameter;
        internal Setting? Setting;
        internal Contract? Section;
        internal string? Table;    // the key of the section
        internal string? About;    // what it is for
        internal Contract? Tables; // of a list's elements; Setting is the list's length
        internal bool Measured;    // whether the length has a definition of its own
        internal string? Map;      // the key of a map; its values are Setting, or Section
        internal Type? Declared;   // of the map
        internal bool Empty;       // of the map: an absent one is empty, not null
    }

    /// <summary>What a key has in place of a name that the user picks.</summary>
    internal const string Named = "<name>";

    // A map: the dictionary to make, whose keys are texts.
    private static Type? MapOf(Type t)
    {
        if (!t.IsGenericType || t.GetGenericArguments() is not [{ } from, { } to])
        {
            return null;
        }
        Type of = t.GetGenericTypeDefinition();
        return from == typeof(string) &&
            (of == typeof(Dictionary<,>) || of == typeof(SortedDictionary<,>) || of == typeof(IDictionary<,>) ||
             of == typeof(IReadOnlyDictionary<,>))
            ? to
            : null;
    }

    private static readonly ConcurrentDictionary<Type, Contract> Known = new();

    private readonly Type type;
    private readonly ConstructorInfo? constructor; // null: the one without parameters
    private readonly List<Member> members = [];

    internal static Contract Of(Type t) => Known.GetOrAdd(t, static k => new Contract(k, null, "", []));

    // As many as the program names, so not kept.
    internal static Contract Of(Type t, string under) => new(t, null, under + ".", []);

    private Contract(Type t, object? initial, string prefix, IReadOnlyList<Type> within)
    {
        type = t;
        if (within.Contains(t))
        {
            throw Wrong(prefix.TrimEnd('.'), $"a {t.Name} inside itself");
        }
        if (t.IsAbstract || t.IsInterface || t == typeof(object) || typeof(IEnumerable).IsAssignableFrom(t))
        {
            throw Wrong(prefix.TrimEnd('.'), $"no configuration value is a {t.Name}; give it a static Parse(string)");
        }
        List<Type> inside = [.. within, t];
        // A struct can be made without its constructor, and has then none of the
        // defaults that a record struct's parameters give.
        if (t.GetConstructor(Type.EmptyTypes) is null && (!t.IsValueType || t.GetConstructors().Length > 0))
        {
            constructor = t.GetConstructors().OrderByDescending(c => c.GetParameters().Length).FirstOrDefault()
                ?? throw Wrong(prefix.TrimEnd('.'), $"a {t.Name} has no public constructor");
        }
        initial ??= constructor is null ? Activator.CreateInstance(t) : null;
        PropertyInfo[] properties = t.GetProperties(BindingFlags.Public | BindingFlags.Instance);
        var taken = new HashSet<PropertyInfo>();
        foreach (ParameterInfo p in constructor?.GetParameters() ?? [])
        {
            PropertyInfo? twin = properties.FirstOrDefault(
                q => string.Equals(q.Name, p.Name, StringComparison.OrdinalIgnoreCase));
            if (twin is not null)
            {
                taken.Add(twin);
            }
            bool given = initial is not null && twin is not null;
            object? value = given ? twin!.GetValue(initial) : p.HasDefaultValue ? p.DefaultValue : null;
            if (value is null && p.HasDefaultValue && p.ParameterType.IsValueType &&
                Nullable.GetUnderlyingType(p.ParameterType) is null)
            {
                value = Activator.CreateInstance(p.ParameterType); // = default
            }
            NullabilityState nullable = new NullabilityInfoContext().Create(p).WriteState;
            Add(new Member { Parameter = p, Property = twin }, p.Name!, p.ParameterType, nullable,
                value, value is null, prefix, inside);
        }
        foreach (PropertyInfo q in properties)
        {
            if (taken.Contains(q) || q.SetMethod is not { IsPublic: true } || q.GetMethod is null ||
                q.GetIndexParameters().Length > 0)
            {
                continue;
            }
            // Beside a constructor's parameters nothing says what such a property
            // starts as: it stays as constructed when its key has no value.
            bool must = q.IsDefined(typeof(RequiredMemberAttribute));
            object? value = initial is null || must ? null : q.GetValue(initial);
            NullabilityState own = new NullabilityInfoContext().Create(q).WriteState;
            Add(new Member { Property = q }, q.Name, q.PropertyType,
                initial is null && !must ? NullabilityState.Nullable : own, value, must, prefix, inside,
                own == NullabilityState.Nullable);
        }
    }

    private void Add(Member m, string name, Type declared, NullabilityState nullable, object? value,
                     bool must, string prefix, List<Type> inside, bool takesNull = true)
    {
        T? Say<T>() where T : Attribute => m.Parameter?.GetCustomAttribute<T>() ?? m.Property?.GetCustomAttribute<T>();
        IEnumerable<T> All<T>() where T : Attribute =>
            (m.Parameter?.GetCustomAttributes<T>() ?? []).Concat(m.Property?.GetCustomAttributes<T>() ?? []);

        string key = prefix + (Say<ConfigKeyAttribute>()?.Name ?? Scalar.KeyName(name));
        Type t = Nullable.GetUnderlyingType(declared) ?? declared;
        bool list = false;
        bool open = nullable == NullabilityState.Nullable; // its key may have no value
        if (MapOf(t) is { } named)
        {
            if (value is IEnumerable full && full.Cast<object>().Any())
            {
                throw Wrong(key, "the default of a map is empty");
            }
            if (Say<RequiredAttribute>() is not null)
            {
                throw Wrong(key, "a map is empty when no name is there, and not required");
            }
            m.Map = key;
            m.Declared = t;
            m.Empty = nullable != NullabilityState.Nullable || value is not null;
            key += "." + Named;
            declared = t = Nullable.GetUnderlyingType(named) ?? named;
            value = null;
            nullable = NullabilityState.Nullable; // no definition of a name is required
            must = false;
            open = false;
        }
        Scalar? item = Scalar.Of(t);
        if (item is null && m.Map is not null && ElementOf(t) is not null)
        {
            throw Wrong(key, "a map has values or sections, and no lists; a list is a section's");
        }
        if (item is null && ElementOf(t) is { } element)
        {
            item = Scalar.Of(element);
            list = true;
            if (item is null)
            {
                if (value is IEnumerable full && full.Cast<object>().Any())
                {
                    throw Wrong(key, "the default of a list of tables is empty");
                }
                if (Say<RangeAttribute>() is not null)
                {
                    throw Wrong(key, "how many tables there may be is MinLength and MaxLength");
                }
                if (Say<SecretAttribute>() is not null)
                {
                    throw Wrong(key, "a list of tables is no secret; their properties are");
                }
                m.Tables = new Contract(element, null, key + ".*.", inside);
                item = Scalar.Of(typeof(long))!;
            }
        }
        if (item is null)
        {
            if (Say<SecretAttribute>() is not null || Say<RestartAttribute>() is not null || Say<RangeAttribute>() is not null)
            {
                throw Wrong(key, "a section is not marked; its properties are");
            }
            m.Section = new Contract(t, m.Map is null ? value : null, key + ".", inside);
            m.Table = m.Map ?? key;
            m.About = Say<DescriptionAttribute>()?.Description;
            members.Add(m);
            return;
        }
        if (Say<RequiredAttribute>() is not null)
        {
            must = true;
            value = null;
        }
        else if (nullable == NullabilityState.Nullable)
        {
            must = must && m.Property?.IsDefined(typeof(RequiredMemberAttribute)) == true;
        }
        else if (value is null)
        {
            must = true;
        }
        if (m.Tables is not null)
        {
            int? least = Say<MinLengthAttribute>()?.Length ?? Say<LengthAttribute>()?.MinimumLength;
            int? most = Say<MaxLengthAttribute>()?.Length ?? Say<LengthAttribute>()?.MaximumLength;
            m.Setting = new Setting
            {
                Key = key + ".count",
                Item = item,
                Declared = t,
                Required = must,
                Empty = value is not null,
                Nullable = open && takesNull,
                Restart = Say<RestartAttribute>() is not null,
                Description = Say<DescriptionAttribute>()?.Description,
                Low = least ?? 0,
                High = most is null or < 0 ? int.MaxValue : most,
            };
            m.Measured = must || open || least is not null || most is not null || m.Setting.Restart ||
                m.Setting.Description is not null;
            members.Add(m);
            return;
        }
        RangeAttribute? range = Say<RangeAttribute>();
        if (range is { MinimumIsExclusive: true } or { MaximumIsExclusive: true })
        {
            throw Wrong(key, "a range has both its ends");
        }
        bool text = item.Kind == Kind.Text && !list;
        m.Setting = new Setting
        {
            Key = key,
            Item = item,
            Declared = declared,
            List = list,
            Required = must,
            Default = value,
            Secret = Say<SecretAttribute>() is not null,
            FileRelative = Say<FileRelativeAttribute>() is not null,
            Counted = Say<CountedAttribute>() is not null,
            Hidden = Say<HiddenAttribute>() is not null,
            Nullable = open && takesNull,
            Command = Say<CommandAttribute>() is not null,
            Argument = Say<ArgumentAttribute>() is not null,
            Aliases = All<AliasAttribute>().Select(a => a.Name).ToArray(),
            Restart = Say<RestartAttribute>() is not null,
            Description = Say<DescriptionAttribute>()?.Description,
            Allowed = Say<AllowedValuesAttribute>()?.Values.Where(v => v is not null).Cast<object>().ToArray(),
            Format = Say<FormatAttribute>()?.Format,
            Step = Say<StepAttribute>()?.By,
            Unique = Say<UniqueAttribute>() is not null,
            Low = range?.Minimum,
            High = range?.Maximum,
            MinLength = text ? Say<StringLengthAttribute>()?.MinimumLength ?? Say<MinLengthAttribute>()?.Length ?? 0 : 0,
            MaxLength = text ? Say<StringLengthAttribute>()?.MaximumLength ?? Say<MaxLengthAttribute>()?.Length ?? 0 : 0,
        };
        if (m.Setting.Allowed is not null && item.NativeType != NativeValue.Text)
        {
            throw Wrong(key, "only a text has allowed values");
        }
        if (m.Setting.Format is not null && item.NativeType != NativeValue.Text)
        {
            throw Wrong(key, "only a text has a format");
        }
        if (m.Setting.Step is long step && (item.NativeType != NativeValue.Int || item.Kind == Kind.Duration || step < 1))
        {
            throw Wrong(key, "a step is of a whole number, and is 1 or more");
        }
        members.Add(m);
    }

    /// <summary>The T of a T[], a List&lt;T&gt;, or an interface a T[] has.</summary>
    internal static Type? ElementOf(Type t)
    {
        if (t.IsArray)
        {
            return t.GetArrayRank() == 1 ? t.GetElementType() : null;
        }
        if (!t.IsGenericType || t.GetGenericArguments().Length != 1)
        {
            return null;
        }
        Type of = t.GetGenericTypeDefinition();
        return of == typeof(List<>) || of == typeof(HashSet<>) || of == typeof(IEnumerable<>) ||
                       of == typeof(IList<>) || of == typeof(ICollection<>) || of == typeof(IReadOnlyList<>) ||
                       of == typeof(IReadOnlyCollection<>)
            ? t.GetGenericArguments()[0]
            : null;
    }

    private static ArgumentException Wrong(string key, string why) =>
        new($"configforge: {(key.Length > 0 ? key : "the type")}: {why}");

    internal unsafe void Define(IntPtr builder, Pins pins)
    {
        foreach (Member m in members)
        {
            if (m.Setting?.Item.Type == typeof(decimal))
            {
                NativeNumbers o;
                Native.cf_number_options_init(&o);
                o.KeepText = 1;
                _ = Native.cf_builder_numbers(builder, &o);
            }
            m.Section?.Define(builder, pins);
            if (!string.IsNullOrEmpty(m.About) && m.Section!.members.Count > 0)
            {
                _ = Native.cf_builder_describe(builder, pins.Text(m.Table!), pins.Text(m.About));
            }
            m.Tables?.Define(builder, pins);
            if (m.Tables is not null && !m.Measured)
            {
                continue;
            }
            try
            {
                m.Setting?.Define(builder, pins);
            }
            catch (Exception e) when (e is FormatException or OverflowException or InvalidCastException)
            {
                throw Wrong(m.Setting!.Key, e.Message);
            }
        }
    }

    internal object Read(Config c) => Read(c, []);

    private object Read(Config c, IReadOnlyList<string> at)
    {
        List<object?> values = members.ConvertAll(
            m => m.Map is not null ? Names(m, c, at) : m.Section?.Read(c, at) ?? Value(m, c, at));
        object made;
        if (constructor is null)
        {
            made = Activator.CreateInstance(type)!;
        }
        else
        {
            made = constructor.Invoke(
                constructor.GetParameters().Select(p => values[members.FindIndex(m => m.Parameter == p)]).ToArray());
        }
        for (int i = 0; i < members.Count; ++i)
        {
            if (members[i].Parameter is null && (values[i] is not null || constructor is null))
            {
                members[i].Property!.SetValue(made, values[i]);
            }
        }
        return made;
    }

    private static object? Names(Member m, Config c, IReadOnlyList<string> at)
    {
        IReadOnlyList<string> names = c.Children(Setting.KeyAt(m.Map!, at));
        if (names.Count == 0 && !m.Empty)
        {
            return null;
        }
        Type of = m.Declared!.GetGenericArguments()[1];
        var all = (IDictionary)Activator.CreateInstance(typeof(Dictionary<,>).MakeGenericType(typeof(string), of))!;
        foreach (string name in names)
        {
            string[] one = [.. at, name];
            all.Add(name, m.Section is not null ? m.Section.Read(c, one) : Value(m, c, one));
        }
        return m.Declared.IsAssignableFrom(all.GetType()) ? all : Activator.CreateInstance(m.Declared, all);
    }

    /// <summary>Every member's value into the edit, each as Read reads it.</summary>
    internal void Write(Edit e, Config c, object from, IReadOnlyList<string> at)
    {
        foreach (Member m in members)
        {
            string? map = m.Map is null ? null : Setting.KeyAt(m.Map, at);
            if (m.Property?.GetMethod is null)
            {
                throw Wrong(map ?? m.Setting?.Key ?? m.Parameter!.Name!, "no property gives the parameter's value");
            }
            object? v = m.Property.GetValue(from);
            if (map is null)
            {
                Write(m, e, c, v, at);
                continue;
            }
            _ = e.Unset(map); // the names that are no more
            foreach (object pair in (IEnumerable?)v ?? Array.Empty<object>())
            {
                Type p = pair.GetType();
                string name = (string)p.GetProperty("Key")!.GetValue(pair)!;
                if (name.Length == 0 || name.Contains('.', StringComparison.Ordinal))
                {
                    throw Scalar.Unwritten(map, $"\"{name}\" is no part of a key");
                }
                object? value = p.GetProperty("Value")!.GetValue(pair)
                    ?? throw Scalar.Unwritten($"{map}.{name}", "null is no value of a name");
                Write(m, e, c, value, [.. at, name]);
            }
        }
    }

    /// <summary>A section that is null: none of its keys stays.</summary>
    private void Unset(Edit e, IReadOnlyList<string> at)
    {
        foreach (Member m in members)
        {
            if (m.Map is null && m.Section is not null)
            {
                m.Section.Unset(e, at);
                continue;
            }
            string key = Setting.KeyAt(m.Map ?? m.Setting!.Key, at);
            _ = e.Unset(m.Map is null && m.Tables is not null ? key[..^".count".Length] : key);
        }
    }

    private static void Write(Member m, Edit e, Config c, object? v, IReadOnlyList<string> at)
    {
        if (m.Section is not null)
        {
            if (v is null)
            {
                m.Section.Unset(e, at);
            }
            else
            {
                m.Section.Write(e, c, v, at);
            }
            return;
        }
        string key = m.Setting!.KeyAt(at);
        if (m.Tables is null && !m.Setting.List)
        {
            _ = v is null ? e.Unset(key) : m.Setting.Item.Write(e, c, key, v, m.Setting.Default);
            return;
        }
        if (m.Tables is not null)
        {
            key = key[..^".count".Length];
        }
        if (v is null)
        {
            _ = e.Unset(key);
            return;
        }
        object[] own = m.Setting.Default is IEnumerable all ? [.. all.Cast<object>()] : [];
        int n = 0;
        ++e.Lists;
        foreach (object? item in (IEnumerable)v)
        {
            string i = n.ToString(CultureInfo.InvariantCulture);
            ++n;
            if (item is null)
            {
                throw Scalar.Unwritten($"{key}.{i}", "null is no value of a list");
            }
            if (m.Tables is not null)
            {
                m.Tables.Write(e, c, item, [.. at, i]);
            }
            else
            {
                _ = m.Setting.Item.Write(e, c, $"{key}.{i}", item, n <= own.Length ? own[n - 1] : null);
            }
        }
        --e.Lists;
        _ = e.Set(key + ".count", (long)n);
    }

    private static object? Value(Member m, Config c, IReadOnlyList<string> at)
    {
        object? v = m.Setting!.Read(c, at);
        if (m.Tables is not null && (v is not null || m.Setting.Empty))
        {
            var all = Array.CreateInstance(m.Tables.type, checked((int)(long)(v ?? 0L)));
            for (int i = 0; i < all.Length; ++i)
            {
                all.SetValue(m.Tables.Read(c, [.. at, i.ToString(CultureInfo.InvariantCulture)]), i);
            }
            return m.Setting.Collection(all);
        }
        return v is null && m.Setting.Required ? throw Config.Refused(5, m.Setting.KeyAt(at)) /* CF_E_REQUIRED */ : v;
    }
}
