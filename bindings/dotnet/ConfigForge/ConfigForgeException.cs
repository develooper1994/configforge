// The library's one error, as every binding carries it.
using System;

namespace ConfigForge;

/// <summary>What went wrong, with the key and the source: the C library's
/// one error. <see cref="Exception.Message"/> is the message a person reads,
/// the library's own.</summary>
public sealed class ConfigForgeException : Exception
{
    /// <summary>The library's code (<c>cf_code</c>); 0 for a refusal of the
    /// binding's own, such as a native library it cannot use.</summary>
    public int Code { get; }

    /// <summary>The code's name, such as <c>range</c>.</summary>
    public string Name { get; }

    /// <summary>The key, or "" when the error has none.</summary>
    public string Key { get; }

    /// <summary>The configuration source's name, or "" when the error has
    /// none. It hides <see cref="Exception.Source"/>, the object that threw,
    /// which stays what the runtime sets.</summary>
    public new string Source { get; }

    /// <summary>The reason's name, such as <c>number-range</c>, or "".</summary>
    public string Reason { get; }

    /// <summary>The line in the source, from 1; 0 when unknown.</summary>
    public int Line { get; }

    /// <summary>The column in the source, from 1; 0 when unknown.</summary>
    public int Column { get; }

    internal ConfigForgeException(int code, string name, string key, string source,
                                  string message, string reason, int line, int column)
        : base(message)
    {
        Code = code;
        Name = name;
        Key = key;
        Source = source;
        Reason = reason;
        Line = line;
        Column = column;
    }

    internal ConfigForgeException(string message)
        : this(0, "", "", "", message, "", 0, 0)
    {
    }
}
