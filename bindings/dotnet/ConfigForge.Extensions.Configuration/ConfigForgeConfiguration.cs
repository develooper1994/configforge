// ConfigForge under Microsoft.Extensions.Configuration (Y-55, D-256): a provider
// whose data is a resolved ConfigForge configuration, a.b as a:b.
using System;
using System.Collections.Generic;
using System.Diagnostics.CodeAnalysis;
using System.Text;
using System.Threading;
using ConfigForge;
using ConfigForge.Extensions.Configuration;

namespace ConfigForge.Extensions.Configuration
{
    /// <summary>What <c>AddConfigForge</c> adds.</summary>
    public sealed class ConfigForgeConfigurationSource : Microsoft.Extensions.Configuration.IConfigurationSource
    {
        /// <summary>Makes the builder, once for each load.</summary>
        public required Func<Builder> Build { get; init; }

        /// <summary>How often to resolve again; null, which it starts as, is only
        /// when the program calls <c>IConfigurationRoot.Reload</c>. The change token
        /// fires when a value is another one.</summary>
        public TimeSpan? ReloadEvery { get; set; }

        /// <summary>Told of a timed reload that was refused; the values stay as
        /// they were.</summary>
        public Action<ConfigForgeException>? OnRefused { get; set; }

        /// <summary>A segment of a key as its name here; null keeps it.
        /// <see cref="PascalCase"/> makes <c>server_port</c> bind to a property
        /// <c>ServerPort</c>.</summary>
        public Func<string, string>? Segment { get; set; }

        /// <summary><c>server_port</c> as <c>ServerPort</c>.</summary>
        public static string PascalCase(string segment)
        {
            ArgumentNullException.ThrowIfNull(segment);
            var s = new StringBuilder(segment.Length);
            bool start = true;
            foreach (char c in segment)
            {
                if (c == '_')
                {
                    start = true;
                    continue;
                }
                s.Append(start ? char.ToUpperInvariant(c) : c);
                start = false;
            }
            return s.Length > 0 ? s.ToString() : segment;
        }

        Microsoft.Extensions.Configuration.IConfigurationProvider
            Microsoft.Extensions.Configuration.IConfigurationSource.Build(
                Microsoft.Extensions.Configuration.IConfigurationBuilder builder) =>
            new ConfigForgeConfigurationProvider(this);
    }

    /// <summary>The provider; it holds the values and no native memory.</summary>
    public sealed class ConfigForgeConfigurationProvider :
        Microsoft.Extensions.Configuration.ConfigurationProvider, IDisposable
    {
        private readonly ConfigForgeConfigurationSource source;
        private readonly object gate = new();
        private Timer? timer;
        private bool loaded;
        private bool disposed;

        internal ConfigForgeConfigurationProvider(ConfigForgeConfigurationSource source) => this.source = source;

        /// <summary>Resolves the sources. Throws <see cref="ConfigForgeException"/>
        /// when they are refused, with the values as they were.</summary>
        public override void Load()
        {
            bool changed;
            lock (gate)
            {
                Dictionary<string, string?> next = Values();
                changed = loaded && !Same(next);
                Data = next;
                loaded = true;
                if (timer is null && !disposed && source.ReloadEvery is { } every)
                {
                    timer = new Timer(static p => ((ConfigForgeConfigurationProvider)p!).Again(), this,
                                      every, Timeout.InfiniteTimeSpan);
                }
            }
            if (changed)
            {
                OnReload();
            }
        }

        private void Again()
        {
            try
            {
                Load();
            }
            catch (ConfigForgeException e)
            {
                source.OnRefused?.Invoke(e);
            }
            finally
            {
                // One at a time: the next begins when this one is over.
                lock (gate)
                {
                    if (!disposed)
                    {
                        timer?.Change(source.ReloadEvery ?? Timeout.InfiniteTimeSpan, Timeout.InfiniteTimeSpan);
                    }
                }
            }
        }

        private Dictionary<string, string?> Values()
        {
            using Builder b = source.Build();
            using Config c = b.Create();
            var all = new Dictionary<string, string?>(StringComparer.OrdinalIgnoreCase);
            foreach (KeyValuePair<string, string> kv in c.Values())
            {
                all[Name(kv.Key)] = kv.Value;
            }
            return all;
        }

        private string Name(string key)
        {
            if (source.Segment is null)
            {
                return key.Replace('.', ':');
            }
            string[] parts = key.Split('.');
            for (int i = 0; i < parts.Length; ++i)
            {
                parts[i] = source.Segment(parts[i]);
            }
            return string.Join(':', parts);
        }

        private bool Same(Dictionary<string, string?> next)
        {
            if (next.Count != Data.Count)
            {
                return false;
            }
            foreach (KeyValuePair<string, string?> kv in next)
            {
                if (!Data.TryGetValue(kv.Key, out string? now) || now != kv.Value)
                {
                    return false;
                }
            }
            return true;
        }

        /// <summary>Stops reloading.</summary>
        public void Dispose()
        {
            lock (gate)
            {
                disposed = true;
                timer?.Dispose();
                timer = null;
            }
        }
    }
}

namespace Microsoft.Extensions.Configuration
{
    /// <summary>Adds ConfigForge to a configuration.</summary>
    public static class ConfigForgeConfigurationExtensions
    {
        /// <summary>The values of the configuration <paramref name="build"/>'s
        /// builder resolves to, a key <c>a.b</c> as <c>a:b</c> and a list's items as
        /// <c>a:0</c>, <c>a:1</c>. It is called again for each reload.</summary>
        public static IConfigurationBuilder AddConfigForge(
            this IConfigurationBuilder builder, Func<Builder> build,
            Action<ConfigForgeConfigurationSource>? configure = null)
        {
            ArgumentNullException.ThrowIfNull(builder);
            ArgumentNullException.ThrowIfNull(build);
            var source = new ConfigForgeConfigurationSource { Build = build };
            configure?.Invoke(source);
            return builder.Add(source);
        }

        /// <summary>As <see cref="Config.Load{T}"/>: the command line, the environment
        /// and the defaults under the contract of <typeparamref name="T"/>, its
        /// properties under their own names, so that <c>Bind</c> and
        /// <c>IOptions&lt;T&gt;</c> find them.</summary>
        [RequiresUnreferencedCode("T's properties are read by reflection.")]
        [RequiresDynamicCode("T's properties are read by reflection.")]
        public static IConfigurationBuilder AddConfigForge<T>(
            this IConfigurationBuilder builder, string name, string[] args,
            Action<ConfigForgeConfigurationSource>? configure = null) where T : notnull
        {
            ArgumentNullException.ThrowIfNull(name);
            ArgumentNullException.ThrowIfNull(args);
            return builder.AddConfigForge(
                () => Builder.App(name, [name, .. args]).Define<T>().Unknown(UnknownPolicy.Reject),
                source =>
                {
                    source.Segment = ConfigForgeConfigurationSource.PascalCase;
                    configure?.Invoke(source);
                });
        }
    }
}
