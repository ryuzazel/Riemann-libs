using System.Collections.Concurrent;
using System.Diagnostics;
using System.Runtime.InteropServices;
using System.Text;
using System.Text.Json;

namespace Riemann;

public class RiemannException : Exception
{
    public RiemannException(string message) : base(message) { }
}

/// <summary>
/// Runs the bundled <c>fetch</c> binary and returns the decrypted JSON as a string.
/// <code>
/// var json = Client.Fetch("ak_&lt;auth&gt;.&lt;secret&gt;");                // default server
/// var json = Client.Fetch("ak_...", "https://my-server");           // explicit server
/// var json = Client.Fetch();                                       // RIEMANN_KEY / RIEMANN_SERVER
/// </code>
/// </summary>
public static class Client
{
    public const string DefaultServer = "http://localhost:8080";
    private const int TimeoutMs = 45_000;

    /// <summary>Null arguments fall back to RIEMANN_KEY / RIEMANN_SERVER / http://localhost:8080.</summary>
    public static string Fetch(string? key = null, string? server = null) => FetchOnce(key, server, false);

    private static string FetchOnce(string? key, string? server, bool last)
    {
        key = Pick(key, "RIEMANN_KEY");
        if (key is null) throw new RiemannException("missing API key: pass it as an argument or set RIEMANN_KEY");
        server = Pick(server, "RIEMANN_SERVER") ?? DefaultServer;

        var psi = new ProcessStartInfo(FindBinary())
        {
            RedirectStandardOutput = true,
            RedirectStandardError = true,
            RedirectStandardInput = true,
            UseShellExecute = false,
            CreateNoWindow = true,
            StandardOutputEncoding = Encoding.UTF8,
            StandardErrorEncoding = Encoding.UTF8,
        };
        psi.ArgumentList.Add("-server");
        psi.ArgumentList.Add(server);
        if (last) psi.ArgumentList.Add("-last");
        psi.Environment["RIEMANN_KEY"] = key; // key goes through the child's environment, never argv

        Process p;
        try { p = Process.Start(psi) ?? throw new RiemannException("could not run fetch"); }
        catch (System.ComponentModel.Win32Exception e)
        {
            throw new RiemannException("fetch binary not found or not executable (set RIEMANN_FETCH, " +
                "put it next to the library, in bin/, or on PATH): " + e.Message);
        }
        using (p)
        {
            p.StandardInput.Close();
            // read stdout and stderr in parallel: avoids deadlocks when a pipe fills up
            var outTask = p.StandardOutput.ReadToEndAsync();
            var errTask = p.StandardError.ReadToEndAsync();
            if (!p.WaitForExit(TimeoutMs))
            {
                try { p.Kill(true); } catch { }
                throw new RiemannException("fetch timed out after 45s");
            }
            p.WaitForExit(); // make sure the async reads have finished
            var stdout = outTask.GetAwaiter().GetResult();
            if (p.ExitCode != 0)
            {
                var err = errTask.GetAwaiter().GetResult().Trim();
                throw new RiemannException("fetch failed: " + (err.Length == 0 ? $"exit code {p.ExitCode}" : err));
            }
            return stdout;
        }
    }

    private static string? Pick(string? arg, string envName)
    {
        if (!string.IsNullOrEmpty(arg)) return arg;
        var e = Environment.GetEnvironmentVariable(envName);
        return string.IsNullOrEmpty(e) ? null : e;
    }

    private static string FindBinary()
    {
        var env = Environment.GetEnvironmentVariable("RIEMANN_FETCH");
        if (!string.IsNullOrEmpty(env)) return env;

        var os = RuntimeInformation.IsOSPlatform(OSPlatform.Windows) ? "windows"
               : RuntimeInformation.IsOSPlatform(OSPlatform.OSX) ? "darwin" : "linux";
        var arch = RuntimeInformation.OSArchitecture == Architecture.Arm64 ? "arm64" : "amd64";
        var name = $"fetch-{os}-{arch}" + (os == "windows" ? ".exe" : "");
        // Only absolute PATH folders, never the current one: a planted file would get the key.
        var ext = os == "windows" ? ".exe" : "";
        foreach (var n in new[] { name, "fetch" + ext })
            foreach (var d in (Environment.GetEnvironmentVariable("PATH") ?? "").Split(Path.PathSeparator))
                if (Path.IsPathFullyQualified(d) && File.Exists(Path.Combine(d, n))) return Path.Combine(d, n);
        throw new RiemannException("fetch not found (set RIEMANN_FETCH or put fetch on PATH)");
    }

    // ===================== Same features as CnR =====================

    /// <summary>CnR <c>riemann()</c>: the parsed JSON.</summary>
    public static JsonElement Data(string? key = null, string? server = null) => Parse(Fetch(key, server));

    /// <summary>CnR <c>riemannLast()</c>: only the newest record.</summary>
    public static JsonElement Last(string? key = null, string? server = null) => Parse(FetchOnce(key, server, true));

    /// <summary>CnR <c>riemannWatch()</c>. since: resume after this data version, or -1 for "now".</summary>
    public static Watcher Watch(string? key = null, string? server = null, bool snapshot = false, long since = -1)
    {
        if (snapshot && since >= 0) throw new RiemannException("snapshot and since cannot be used together");
        var flags = new List<string>();
        if (snapshot) flags.Add("-snapshot");
        if (since >= 0) { flags.Add("-since"); flags.Add(since.ToString()); }
        return new Watcher(key, server, flags, false);
    }

    /// <summary>CnR <c>riemannWatchLast()</c>: read it with <see cref="Watcher.Latest"/>.</summary>
    public static Watcher WatchLast(string? key = null, string? server = null) =>
        new(key, server, new List<string> { "-last" }, true);

    internal static JsonElement Parse(string text)
    {
        try
        {
            using var doc = JsonDocument.Parse(string.IsNullOrWhiteSpace(text) ? "null" : text);
            return doc.RootElement.Clone();
        }
        catch (JsonException e) { throw new RiemannException("the response is not valid JSON: " + e.Message); }
    }

    /// <summary>A live subscription. Dispose it (<c>using</c>) to stop the fetch process.</summary>
    public sealed class Watcher : IDisposable
    {
        private readonly BlockingCollection<string> _queue = new(1024); // full = fetch waits
        private readonly Queue<string> _pre = new();
        private readonly ConcurrentQueue<string> _errLines = new();
        private readonly CancellationTokenSource _stop = new();
        private readonly Process _p;
        private readonly Thread _errThread;
        private readonly bool _lastMode;
        private bool _closed;
        private string? _latestLine;

        internal Watcher(string? key, string? server, List<string> flags, bool lastMode)
        {
            _lastMode = lastMode;
            key = Pick(key, "RIEMANN_KEY");
            if (key is null) throw new RiemannException("missing API key: pass it as an argument or set RIEMANN_KEY");
            server = Pick(server, "RIEMANN_SERVER") ?? DefaultServer;
            var psi = new ProcessStartInfo(FindBinary())
            {
                RedirectStandardOutput = true,
                RedirectStandardError = true,
                RedirectStandardInput = true,
                UseShellExecute = false,
                CreateNoWindow = true,
                StandardOutputEncoding = Encoding.UTF8,
                StandardErrorEncoding = Encoding.UTF8,
            };
            foreach (var a in new[] { "-watch", "-server", server, "-exit-on-stdin-eof" }.Concat(flags))
                psi.ArgumentList.Add(a);
            psi.Environment["RIEMANN_KEY"] = key;
            try { _p = Process.Start(psi) ?? throw new RiemannException("could not run fetch"); }
            catch (System.ComponentModel.Win32Exception e) { throw new RiemannException("could not run fetch: " + e.Message); }

            _errThread = Background(() =>
            {
                while (_p.StandardError.ReadLine() is { } l)
                {
                    _errLines.Enqueue(l);
                    if (_errLines.Count > 40) _errLines.TryDequeue(out _);
                }
            });
            Background(() =>
            {
                try
                {
                    while (_p.StandardOutput.ReadLine() is { } l)
                        if (l.Length > 0) _queue.Add(l, _stop.Token);
                }
                finally { _queue.CompleteAdding(); }
            });

            var clock = Stopwatch.StartNew();
            while (true) // return only once subscribed
            {
                var line = Poll((int)Math.Max(0, TimeoutMs - clock.ElapsedMilliseconds), out var eof);
                if (line is null)
                {
                    var why = eof ? "fetch failed: " + LastError() : "timed out waiting for the subscription";
                    Dispose();
                    throw new RiemannException(why);
                }
                _pre.Enqueue(line);
                if (IsType(line, "ready")) break;
            }
        }

        private static Thread Background(Action body)
        {
            var t = new Thread(() =>
            {
                try { body(); }
                catch (Exception e) when (e is IOException or OperationCanceledException or ObjectDisposedException) { }
            })
            { IsBackground = true };
            t.Start();
            return t;
        }

        private static bool IsType(string line, string type) =>
            line.StartsWith("{\"type\":\"" + type + "\"", StringComparison.Ordinal);

        /// <summary>A line, or null: eof tells whether fetch ended or the time ran out.</summary>
        private string? Poll(int timeoutMs, out bool eof)
        {
            var got = _queue.TryTake(out var line, timeoutMs < 0 ? Timeout.Infinite : timeoutMs);
            eof = !got && _queue.IsCompleted;
            return got ? line : null;
        }

        private string LastError()
        {
            _errThread.Join(1000);
            var lines = _errLines.ToArray();
            var error = lines.LastOrDefault(l => l.StartsWith("error: "));
            if (error != null) return error[7..];
            return lines.LastOrDefault(l => l.Length > 0 && !l.StartsWith("key fingerprint:") && !l.StartsWith("waiting for"))
                ?? "the fetch process ended unexpectedly";
        }

        private void CheckOpen()
        {
            if (_closed) throw new RiemannException("the watcher is closed");
        }

        /// <summary>Next event; {"type":"idle"} if nothing arrived within timeoutMs (-1: wait).</summary>
        public JsonElement Next(int timeoutMs = -1)
        {
            CheckOpen();
            var eof = false;
            var line = _pre.Count > 0 ? _pre.Dequeue() : Poll(timeoutMs, out eof);
            if (line != null) return Parse(line);
            if (eof) throw new RiemannException("the watcher stopped: " + LastError());
            return Parse("{\"type\":\"idle\"}");
        }

        /// <summary>Newest record (WatchLast only); the same one again if nothing newer within timeoutMs.</summary>
        public JsonElement Latest(int timeoutMs = -1)
        {
            CheckOpen();
            if (!_lastMode) throw new RiemannException("Latest() needs a handle from WatchLast()");
            string? found = null;
            while (_pre.Count > 0) { var l = _pre.Dequeue(); if (IsType(l, "last")) found = l; }
            var clock = Stopwatch.StartNew();
            var eof = false;
            while (true)
            {
                var wait = found != null ? 0 : timeoutMs < 0 ? -1 : (int)Math.Max(0, timeoutMs - clock.ElapsedMilliseconds);
                var l = Poll(wait, out eof);
                if (l is null) break;
                if (IsType(l, "last")) found = l;
            }
            if (found != null) _latestLine = found;
            else if (eof) throw new RiemannException("the watcher stopped: " + LastError());
            if (_latestLine is null) throw new RiemannException("no data yet");
            return Parse(_latestLine).GetProperty("record");
        }

        /// <summary>Calls onEvent for every event until it returns false.</summary>
        public void Listen(Func<JsonElement, bool> onEvent)
        {
            while (onEvent(Next())) { }
        }

        public void Dispose()
        {
            if (_closed) return;
            _closed = true;
            _stop.Cancel();
            try { _p.StandardInput.Close(); } catch (IOException) { } // fetch leaves by itself
            if (!_p.WaitForExit(2000)) { try { _p.Kill(true); } catch { } }
            _p.Dispose();
        }
    }
}
