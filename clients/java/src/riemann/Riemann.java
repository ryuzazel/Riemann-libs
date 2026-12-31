package riemann;

import java.io.File;
import java.io.IOException;
import java.io.InputStream;
import java.nio.charset.StandardCharsets;
import java.util.ArrayList;
import java.util.LinkedHashMap;
import java.util.List;
import java.util.Map;
import java.util.concurrent.CompletableFuture;
import java.util.concurrent.LinkedBlockingDeque;
import java.util.concurrent.TimeUnit;
import java.util.function.Predicate;

/**
 * Riemann client: runs the bundled {@code fetch} binary and returns the decrypted JSON as a String.
 *
 * <pre>{@code
 * String json = Riemann.fetch("ak_<auth>.<secret>");                 // default server
 * String json = Riemann.fetch("ak_...", "https://my-server");        // explicit server
 * String json = Riemann.fetch();                                     // RIEMANN_KEY / RIEMANN_SERVER
 * }</pre>
 */
public final class Riemann {
    public static final String DEFAULT_SERVER = "http://localhost:8080";
    private static final long TIMEOUT_SECONDS = 45;

    private Riemann() {}

    public static class RiemannException extends RuntimeException {
        public RiemannException(String m) { super(m); }
    }

    /** Key and server from the environment ({@code RIEMANN_KEY} / {@code RIEMANN_SERVER}). */
    public static String fetch() { return fetch(null, null); }

    /** Uses {@code RIEMANN_SERVER}, else {@code http://localhost:8080}. */
    public static String fetch(String key) { return fetch(key, null); }

    /** Null or empty arguments fall back to RIEMANN_KEY / RIEMANN_SERVER / http://localhost:8080. */
    public static String fetch(String key, String server) {
        return fetchOnce(key, server, false);
    }

    private static String fetchOnce(String key, String server, boolean last) {
        if (isBlank(key)) key = System.getenv("RIEMANN_KEY");
        if (isBlank(key)) throw new RiemannException("missing API key: pass it as an argument or set RIEMANN_KEY");
        if (isBlank(server)) server = System.getenv("RIEMANN_SERVER");
        if (isBlank(server)) server = DEFAULT_SERVER;

        String bin = findBinary();
        ProcessBuilder pb = new ProcessBuilder(bin, "-server", server);
        if (last) pb.command().add("-last");
        pb.environment().put("RIEMANN_KEY", key); // key goes through the child's environment, never argv
        final Process p;
        try {
            p = pb.start();
        } catch (IOException e) {
            throw new RiemannException("could not run fetch: " + e.getMessage());
        }
        try { p.getOutputStream().close(); } catch (IOException ignored) { }
        // read stdout and stderr in parallel: avoids deadlocks when a pipe fills up
        CompletableFuture<byte[]> out = read(p.getInputStream());
        CompletableFuture<byte[]> err = read(p.getErrorStream());
        try {
            if (!p.waitFor(TIMEOUT_SECONDS, TimeUnit.SECONDS)) {
                p.destroyForcibly();
                throw new RiemannException("fetch timed out after " + TIMEOUT_SECONDS + "s");
            }
            String o = new String(out.get(), StandardCharsets.UTF_8);
            if (p.exitValue() != 0) {
                String e = new String(err.get(), StandardCharsets.UTF_8).trim();
                throw new RiemannException("fetch failed: " + (e.isEmpty() ? "exit code " + p.exitValue() : e));
            }
            return o;
        } catch (InterruptedException e) {
            p.destroyForcibly();
            Thread.currentThread().interrupt();
            throw new RiemannException("interrupted");
        } catch (java.util.concurrent.ExecutionException e) {
            throw new RiemannException("error reading fetch output: " + e.getCause());
        }
    }

    private static CompletableFuture<byte[]> read(InputStream in) {
        return CompletableFuture.supplyAsync(() -> {
            try (InputStream i = in) { return i.readAllBytes(); }
            catch (IOException e) { return new byte[0]; }
        });
    }

    private static boolean isBlank(String s) { return s == null || s.isEmpty(); }

    private static String findBinary() {
        String env = System.getenv("RIEMANN_FETCH");
        if (isBlank(env)) env = System.getProperty("riemann.fetch"); // -Driemann.fetch=/caminho/fetch
        if (!isBlank(env)) return env;
        String os = System.getProperty("os.name", "").toLowerCase();
        String sys = os.contains("win") ? "windows" : os.contains("mac") ? "darwin" : "linux";
        String a = System.getProperty("os.arch", "").toLowerCase();
        String arch = (a.contains("aarch64") || a.contains("arm64")) ? "arm64" : "amd64";
        String name = "fetch-" + sys + "-" + arch + (sys.equals("windows") ? ".exe" : "");
        // Only absolute PATH folders, never the current one: a planted file would get the key.
        String path = System.getenv("PATH"), ext = sys.equals("windows") ? ".exe" : "";
        for (String n : new String[] { name, "fetch" + ext }) {
            for (String d : (path == null ? "" : path).split(java.util.regex.Pattern.quote(File.pathSeparator))) {
                File f = new File(d, n);
                if (new File(d).isAbsolute() && f.isFile() && f.canExecute()) return f.getPath();
            }
        }
        throw new RiemannException("fetch not found (set RIEMANN_FETCH or put fetch on PATH)");
    }

    // ===================== Same features as CnR =====================
    // Values: Map<String,Object>, List<Object>, String, Long/Double, Boolean or null.

    /** CnR {@code riemann()}: the parsed JSON. */
    public static Object data(String key, String server) { return parseJson(fetch(key, server)); }

    /** CnR {@code riemannLast()}: only the newest record. */
    public static Object last(String key, String server) { return parseJson(fetchOnce(key, server, true)); }

    /** CnR {@code riemannWatch()}: only what is new from now on. */
    public static Watcher watch(String key, String server) { return watch(key, server, false, -1); }

    /** @param snapshot send the current data first; @param since resume after this version, or -1 */
    public static Watcher watch(String key, String server, boolean snapshot, long since) {
        if (snapshot && since >= 0) throw new RiemannException("snapshot and since cannot be used together");
        java.util.List<String> flags = new java.util.ArrayList<>();
        if (snapshot) flags.add("-snapshot");
        if (since >= 0) { flags.add("-since"); flags.add(Long.toString(since)); }
        return new Watcher(key, server, flags, false);
    }

    /** CnR {@code riemannWatchLast()}: read it with {@link Watcher#latest}. */
    public static Watcher watchLast(String key, String server) {
        return new Watcher(key, server, java.util.List.of("-last"), true);
    }

    /** A live subscription. Close it (try-with-resources) to stop the fetch process. */
    public static final class Watcher implements AutoCloseable {
        private static final String EOF = "";
        private final LinkedBlockingDeque<String> queue = new LinkedBlockingDeque<>(1024); // full = fetch waits
        private final java.util.Deque<String> pre = new java.util.ArrayDeque<>();
        private final java.util.Deque<String> errLines = new java.util.concurrent.ConcurrentLinkedDeque<>();
        private final Process proc;
        private final boolean lastMode;
        private Thread errThread;
        private volatile boolean closed;
        private String latestLine;

        private Watcher(String key, String server, java.util.List<String> flags, boolean lastMode) {
            this.lastMode = lastMode;
            if (isBlank(key)) key = System.getenv("RIEMANN_KEY");
            if (isBlank(key)) throw new RiemannException("missing API key: pass it as an argument or set RIEMANN_KEY");
            if (isBlank(server)) server = System.getenv("RIEMANN_SERVER");
            if (isBlank(server)) server = DEFAULT_SERVER;
            ProcessBuilder pb = new ProcessBuilder(findBinary(), "-watch", "-server", server, "-exit-on-stdin-eof");
            pb.command().addAll(flags);
            pb.environment().put("RIEMANN_KEY", key);
            try { proc = pb.start(); }
            catch (IOException e) { throw new RiemannException("could not run fetch: " + e.getMessage()); }
            errThread = daemon(proc.getErrorStream(), l -> {
                errLines.add(l);
                if (errLines.size() > 40) errLines.poll();
            }, () -> { });
            daemon(proc.getInputStream(), l -> { if (!l.isEmpty()) offer(l); }, () -> offer(EOF));

            long end = System.nanoTime() + TimeUnit.SECONDS.toNanos(TIMEOUT_SECONDS);
            while (true) { // return only once subscribed
                String line = poll(Math.max(0, TimeUnit.NANOSECONDS.toMillis(end - System.nanoTime())));
                if (line == null) { close(); throw new RiemannException("timed out waiting for the subscription"); }
                if (line.equals(EOF)) { String why = lastError(); close(); throw new RiemannException("fetch failed: " + why); }
                pre.add(line);
                if (line.startsWith("{\"type\":\"ready\"")) break;
            }
        }

        private static Thread daemon(InputStream in, java.util.function.Consumer<String> each, Runnable atEnd) {
            Thread t = new Thread(() -> {
                try (java.io.BufferedReader r = new java.io.BufferedReader(
                        new java.io.InputStreamReader(in, StandardCharsets.UTF_8))) {
                    for (String l; (l = r.readLine()) != null; ) each.accept(l);
                } catch (IOException ignored) { }
                atEnd.run();
            });
            t.setDaemon(true);
            t.start();
            return t;
        }

        private void offer(String line) {
            try {
                while (!closed && !queue.offer(line, 100, TimeUnit.MILLISECONDS)) { }
            } catch (InterruptedException ignored) { }
        }

        /** @return a line, EOF, or null on timeout (timeoutMs < 0 waits forever) */
        private String poll(long timeoutMs) {
            try {
                String l = timeoutMs < 0 ? queue.take() : queue.poll(timeoutMs, TimeUnit.MILLISECONDS);
                if (EOF.equals(l)) queue.offerFirst(EOF); // keep answering the same way
                return l;
            } catch (InterruptedException e) {
                Thread.currentThread().interrupt();
                throw new RiemannException("interrupted");
            }
        }

        private String lastError() {
            try { errThread.join(1000); } catch (InterruptedException e) { Thread.currentThread().interrupt(); }
            String keep = "";
            for (String l : errLines) {
                if (l.startsWith("error: ")) return l.substring(7);
                if (!l.isEmpty() && !l.startsWith("key fingerprint:") && !l.startsWith("waiting for")) keep = l;
            }
            return keep.isEmpty() ? "the fetch process ended unexpectedly" : keep;
        }

        private void checkOpen() { if (closed) throw new RiemannException("the watcher is closed"); }

        public Map<String, Object> next() { return next(-1); }

        /** Next event; {@code {type=idle}} if nothing arrived within timeoutMs. */
        @SuppressWarnings("unchecked")
        public Map<String, Object> next(long timeoutMs) {
            checkOpen();
            String line = pre.isEmpty() ? poll(timeoutMs) : pre.poll();
            if (line == null) return Map.of("type", "idle");
            if (line.equals(EOF)) throw new RiemannException("the watcher stopped: " + lastError());
            return (Map<String, Object>) parseJson(line);
        }

        public Object latest() { return latest(-1); }

        /** Newest record (watchLast only); the same one again if nothing newer within timeoutMs. */
        public Object latest(long timeoutMs) {
            checkOpen();
            if (!lastMode) throw new RiemannException("latest() needs a handle from watchLast()");
            String found = null;
            for (String l; !pre.isEmpty(); ) if ((l = pre.poll()).startsWith("{\"type\":\"last\"")) found = l;
            long end = System.nanoTime() + TimeUnit.MILLISECONDS.toNanos(Math.max(0, timeoutMs));
            boolean eof = false;
            while (true) {
                long wait = found != null ? 0
                        : timeoutMs < 0 ? -1 : Math.max(0, TimeUnit.NANOSECONDS.toMillis(end - System.nanoTime()));
                String l = poll(wait);
                if (l == null) break;
                if (l.equals(EOF)) { eof = true; break; }
                if (l.startsWith("{\"type\":\"last\"")) found = l;
            }
            if (found != null) latestLine = found;
            else if (eof) throw new RiemannException("the watcher stopped: " + lastError());
            if (latestLine == null) throw new RiemannException("no data yet");
            return ((Map<?, ?>) parseJson(latestLine)).get("record");
        }

        /** Calls onEvent for every event until it returns false. */
        public void listen(Predicate<Map<String, Object>> onEvent) {
            while (onEvent.test(next())) { }
        }

        @Override
        public void close() {
            closed = true;
            try { proc.getOutputStream().close(); } catch (IOException ignored) { } // fetch leaves by itself
            try {
                if (!proc.waitFor(2, TimeUnit.SECONDS)) proc.destroyForcibly();
            } catch (InterruptedException e) {
                proc.destroyForcibly();
                Thread.currentThread().interrupt();
            }
        }
    }

    // ===================== JSON =====================
    public static Object parseJson(String text) {
        Json j = new Json(text);
        Object v = j.value(0);
        j.ws();
        if (j.i != text.length()) throw j.bad();
        return v;
    }

    private static final class Json {
        final String s;
        int i;
        Json(String s) { this.s = s; }
        RiemannException bad() { return new RiemannException("the response is not valid JSON (position " + i + ")"); }
        void ws() { while (i < s.length() && " \t\r\n".indexOf(s.charAt(i)) >= 0) i++; }
        boolean eat(char c) {
            ws();
            if (i < s.length() && s.charAt(i) == c) { i++; return true; }
            return false;
        }
        Object value(int depth) {
            if (depth > 500) throw bad();
            ws();
            if (eat('{')) {
                Map<String, Object> m = new LinkedHashMap<>();
                if (eat('}')) return m;
                do {
                    ws();
                    String k = string();
                    if (!eat(':')) throw bad();
                    m.put(k, value(depth + 1));
                } while (eat(','));
                if (!eat('}')) throw bad();
                return m;
            }
            if (eat('[')) {
                List<Object> a = new ArrayList<>();
                if (eat(']')) return a;
                do a.add(value(depth + 1)); while (eat(','));
                if (!eat(']')) throw bad();
                return a;
            }
            if (i < s.length() && s.charAt(i) == '"') return string();
            if (s.startsWith("true", i)) { i += 4; return true; }
            if (s.startsWith("false", i)) { i += 5; return false; }
            if (s.startsWith("null", i)) { i += 4; return null; }
            int start = i;
            while (i < s.length() && "+-0123456789.eE".indexOf(s.charAt(i)) >= 0) i++;
            String n = s.substring(start, i);
            try {
                if (n.indexOf('.') < 0 && n.indexOf('e') < 0 && n.indexOf('E') < 0 && n.length() < 19) return Long.valueOf(n);
                return Double.valueOf(n);
            } catch (NumberFormatException e) { throw bad(); }
        }
        String string() {
            if (i >= s.length() || s.charAt(i) != '"') throw bad();
            i++;
            StringBuilder b = new StringBuilder();
            while (i < s.length()) {
                char c = s.charAt(i++);
                if (c == '"') return b.toString();
                if (c != '\\') { b.append(c); continue; }
                if (i >= s.length()) break;
                char e = s.charAt(i++);
                switch (e) {
                    case 'n': b.append('\n'); break;
                    case 't': b.append('\t'); break;
                    case 'r': b.append('\r'); break;
                    case 'b': b.append('\b'); break;
                    case 'f': b.append('\f'); break;
                    case 'u':
                        if (i + 4 > s.length()) throw bad();
                        try { b.append((char) Integer.parseInt(s.substring(i, i + 4), 16)); }
                        catch (NumberFormatException x) { throw bad(); }
                        i += 4;
                        break;
                    case '"': case '\\': case '/': b.append(e); break;
                    default: throw bad();
                }
            }
            throw bad();
        }
    }
}
