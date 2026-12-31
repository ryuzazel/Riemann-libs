package riemann

import java.io.{BufferedReader, File, InputStream, InputStreamReader}
import java.nio.charset.StandardCharsets
import java.util.concurrent.{CompletableFuture, LinkedBlockingDeque, TimeUnit}
import scala.collection.immutable.ListMap

/** Riemann client: runs the bundled `fetch` binary and returns the decrypted JSON as a String.
  *
  * {{{
  * val json = Riemann.fetch("ak_<auth>.<secret>")                // default server
  * val json = Riemann.fetch("ak_...", "https://my-server")       // explicit server
  * val json = Riemann.fetch()                                    // RIEMANN_KEY / RIEMANN_SERVER
  * }}}
  */
object Riemann {
  val DefaultServer = "http://localhost:8080"
  private val TimeoutSeconds = 45L

  final class RiemannException(msg: String) extends RuntimeException(msg)

  /** Null or empty arguments fall back to RIEMANN_KEY / RIEMANN_SERVER / http://localhost:8080. */
  def fetch(key: String = null, server: String = null): String = fetchOnce(key, server, false)

  private def fetchOnce(key: String, server: String, last: Boolean): String = {
    val k = pick(key, "RIEMANN_KEY")
    if (k == null) throw new RiemannException("missing API key: pass it as an argument or set RIEMANN_KEY")
    val s = Option(pick(server, "RIEMANN_SERVER")).getOrElse(DefaultServer)

    val pb = new ProcessBuilder(findBinary(), "-server", s)
    if (last) pb.command().add("-last")
    pb.environment().put("RIEMANN_KEY", k) // key goes through the child's environment, never argv
    val p =
      try pb.start()
      catch { case e: java.io.IOException => throw new RiemannException("could not run fetch: " + e.getMessage) }
    p.getOutputStream.close()
    // read stdout and stderr in parallel: avoids deadlocks when a pipe fills up
    val out = read(p.getInputStream)
    val err = read(p.getErrorStream)
    if (!p.waitFor(TimeoutSeconds, TimeUnit.SECONDS)) {
      p.destroyForcibly()
      throw new RiemannException(s"fetch timed out after ${TimeoutSeconds}s")
    }
    val o = new String(out.get(), StandardCharsets.UTF_8)
    if (p.exitValue() != 0) {
      val e = new String(err.get(), StandardCharsets.UTF_8).trim
      throw new RiemannException("fetch failed: " + (if (e.isEmpty) s"exit code ${p.exitValue()}" else e))
    }
    o
  }

  private def read(in: InputStream): CompletableFuture[Array[Byte]] =
    CompletableFuture.supplyAsync(new java.util.function.Supplier[Array[Byte]] {
      def get(): Array[Byte] =
        try { val i = in; try i.readAllBytes() finally i.close() }
        catch { case _: java.io.IOException => Array.emptyByteArray }
    })

  private def pick(arg: String, envName: String): String = {
    if (arg != null && arg.nonEmpty) arg
    else { val e = System.getenv(envName); if (e == null || e.isEmpty) null else e }
  }

  private def findBinary(): String = {
    val env = Option(System.getenv("RIEMANN_FETCH")).filter(_.nonEmpty)
      .orElse(Option(System.getProperty("riemann.fetch")).filter(_.nonEmpty)) // -Driemann.fetch=/caminho/fetch
    if (env.isDefined) return env.get
    val os = System.getProperty("os.name", "").toLowerCase
    val sys = if (os.contains("win")) "windows" else if (os.contains("mac")) "darwin" else "linux"
    val a = System.getProperty("os.arch", "").toLowerCase
    val arch = if (a.contains("aarch64") || a.contains("arm64")) "arm64" else "amd64"
    val name = s"fetch-$sys-$arch" + (if (sys == "windows") ".exe" else "")
    // Only absolute PATH folders, never the current one: a planted file would get the key.
    val ext = if (sys == "windows") ".exe" else ""
    val found = for {
      n <- Iterator(name, "fetch" + ext)
      d <- Option(System.getenv("PATH")).getOrElse("").split(java.util.regex.Pattern.quote(File.pathSeparator)).iterator
      f = new File(d, n) if new File(d).isAbsolute && f.isFile && f.canExecute
    } yield f.getPath
    found.nextOption().getOrElse(throw new RiemannException("fetch not found (set RIEMANN_FETCH or put fetch on PATH)"))
  }

  // ===================== Same features as CnR =====================
  // Values: ListMap[String, Any], Vector[Any], String, Long/Double, Boolean or null.
  type Event = Map[String, Any]

  /** CnR `riemann()`: the parsed JSON. */
  def data(key: String = null, server: String = null): Any = parseJson(fetch(key, server))

  /** CnR `riemannLast()`: only the newest record. */
  def last(key: String = null, server: String = null): Any = parseJson(fetchOnce(key, server, true))

  /** CnR `riemannWatch()`. `since`: resume after this data version, or -1 for "now". */
  def watch(key: String = null, server: String = null, snapshot: Boolean = false, since: Long = -1): Watcher = {
    if (snapshot && since >= 0) throw new RiemannException("snapshot and since cannot be used together")
    val flags = if (snapshot) Seq("-snapshot") else if (since >= 0) Seq("-since", since.toString) else Seq.empty
    new Watcher(key, server, flags, false)
  }

  /** CnR `riemannWatchLast()`: read it with `latest`. */
  def watchLast(key: String = null, server: String = null): Watcher = new Watcher(key, server, Seq("-last"), true)

  private val Eof = ""
  private def isType(line: String, t: String) = line.startsWith("{\"type\":\"" + t + "\"")

  /** A live subscription. Always `close()` it: that stops the fetch process. */
  final class Watcher private[Riemann] (key: String, server: String, flags: Seq[String], lastMode: Boolean)
      extends AutoCloseable {
    private val queue = new LinkedBlockingDeque[String](1024) // full = fetch waits
    private val pre = scala.collection.mutable.Queue[String]()
    private val errLines = new java.util.concurrent.ConcurrentLinkedDeque[String]()
    @volatile private var closed = false
    private var latestLine: String = null

    private val proc: Process = {
      val k = pick(key, "RIEMANN_KEY")
      if (k == null) throw new RiemannException("missing API key: pass it as an argument or set RIEMANN_KEY")
      val s = Option(pick(server, "RIEMANN_SERVER")).getOrElse(DefaultServer)
      val pb = new ProcessBuilder(findBinary(), "-watch", "-server", s, "-exit-on-stdin-eof")
      flags.foreach(f => pb.command().add(f))
      pb.environment().put("RIEMANN_KEY", k)
      try pb.start()
      catch { case e: java.io.IOException => throw new RiemannException("could not run fetch: " + e.getMessage) }
    }

    private val errThread = daemon(proc.getErrorStream, { l =>
      errLines.add(l)
      if (errLines.size > 40) errLines.poll()
    }, () => ())
    daemon(proc.getInputStream, l => if (l.nonEmpty) offer(l), () => offer(Eof))
    awaitReady()

    private def awaitReady(): Unit = {
      val end = System.nanoTime() + TimeUnit.SECONDS.toNanos(TimeoutSeconds)
      var ready = false
      while (!ready) { // return only once subscribed
        val line = poll(math.max(0L, TimeUnit.NANOSECONDS.toMillis(end - System.nanoTime())))
        if (line == null) { close(); throw new RiemannException("timed out waiting for the subscription") }
        if (line == Eof) { val why = lastError(); close(); throw new RiemannException("fetch failed: " + why) }
        pre.enqueue(line)
        ready = isType(line, "ready")
      }
    }

    private def daemon(in: InputStream, each: String => Unit, atEnd: () => Unit): Thread = {
      val t = new Thread(() => {
        val r = new BufferedReader(new InputStreamReader(in, StandardCharsets.UTF_8))
        try {
          var l = r.readLine()
          while (l != null) { each(l); l = r.readLine() }
        } catch { case _: java.io.IOException => }
        finally r.close()
        atEnd()
      })
      t.setDaemon(true)
      t.start()
      t
    }

    private def offer(line: String): Unit =
      while (!closed && !queue.offer(line, 100, TimeUnit.MILLISECONDS)) {}

    /** A line, Eof, or null on timeout (timeoutMs < 0 waits forever). */
    private def poll(timeoutMs: Long): String = {
      val l = if (timeoutMs < 0) queue.take() else queue.poll(timeoutMs, TimeUnit.MILLISECONDS)
      if (l == Eof) queue.offerFirst(Eof) // keep answering the same way
      l
    }

    private def lastError(): String = {
      errThread.join(1000)
      val lines = errLines.toArray.map(_.toString)
      lines.find(_.startsWith("error: ")).map(_.substring(7))
        .orElse(lines.reverse.find(l => l.nonEmpty && !l.startsWith("key fingerprint:") && !l.startsWith("waiting for")))
        .getOrElse("the fetch process ended unexpectedly")
    }

    private def checkOpen(): Unit = if (closed) throw new RiemannException("the watcher is closed")

    /** Next event; `Map("type" -> "idle")` if nothing arrived within timeoutMs. */
    def next(timeoutMs: Long = -1): Event = {
      checkOpen()
      val line = if (pre.nonEmpty) pre.dequeue() else poll(timeoutMs)
      if (line == null) Map("type" -> "idle")
      else if (line == Eof) throw new RiemannException("the watcher stopped: " + lastError())
      else parseJson(line).asInstanceOf[Event]
    }

    /** Newest record (watchLast only); the same one again if nothing newer within timeoutMs. */
    def latest(timeoutMs: Long = -1): Any = {
      checkOpen()
      if (!lastMode) throw new RiemannException("latest() needs a handle from watchLast()")
      var found: String = null
      while (pre.nonEmpty) { val l = pre.dequeue(); if (isType(l, "last")) found = l }
      val end = System.nanoTime() + TimeUnit.MILLISECONDS.toNanos(math.max(0L, timeoutMs))
      var eof = false
      var more = true
      while (more) {
        val wait =
          if (found != null) 0L
          else if (timeoutMs < 0) -1L
          else math.max(0L, TimeUnit.NANOSECONDS.toMillis(end - System.nanoTime()))
        val l = poll(wait)
        if (l == null) more = false
        else if (l == Eof) { eof = true; more = false }
        else if (isType(l, "last")) found = l
      }
      if (found != null) latestLine = found
      else if (eof) throw new RiemannException("the watcher stopped: " + lastError())
      if (latestLine == null) throw new RiemannException("no data yet")
      parseJson(latestLine).asInstanceOf[Event]("record")
    }

    /** Calls onEvent for every event until it returns false. */
    def listen(onEvent: Event => Boolean): Unit = while (onEvent(next())) {}

    def close(): Unit = {
      closed = true
      try proc.getOutputStream.close() // fetch leaves by itself
      catch { case _: java.io.IOException => }
      if (!proc.waitFor(2, TimeUnit.SECONDS)) proc.destroyForcibly()
    }
  }

  // ===================== JSON =====================
  def parseJson(s: String): Any = {
    var i = 0
    def bad() = new RiemannException(s"the response is not valid JSON (position $i)")
    def ws(): Unit = while (i < s.length && " \t\r\n".indexOf(s.charAt(i).toInt) >= 0) i += 1
    def eat(c: Char): Boolean = { ws(); if (i < s.length && s.charAt(i) == c) { i += 1; true } else false }
    def word(w: String, v: Any): Any = { i += w.length; v }
    def string(): String = {
      if (i >= s.length || s.charAt(i) != '"') throw bad()
      i += 1
      val b = new StringBuilder
      while (i < s.length) {
        val c = s.charAt(i); i += 1
        if (c == '"') return b.toString
        if (c != '\\') b.append(c)
        else {
          if (i >= s.length) throw bad()
          val e = s.charAt(i); i += 1
          e match {
            case 'n' => b.append('\n')
            case 't' => b.append('\t')
            case 'r' => b.append('\r')
            case 'b' => b.append('\b')
            case 'f' => b.append('\f')
            case 'u' =>
              if (i + 4 > s.length) throw bad()
              b.append(Integer.parseInt(s.substring(i, i + 4), 16).toChar)
              i += 4
            case '"' | '\\' | '/' => b.append(e)
            case _ => throw bad()
          }
        }
      }
      throw bad()
    }
    def value(depth: Int): Any = {
      if (depth > 500) throw bad()
      ws()
      if (eat('{')) {
        var m = ListMap.empty[String, Any]
        if (eat('}')) return m
        var more = true
        while (more) {
          ws()
          val k = string()
          if (!eat(':')) throw bad()
          m = m.updated(k, value(depth + 1))
          more = eat(',')
        }
        if (!eat('}')) throw bad()
        m
      } else if (eat('[')) {
        var a = Vector.empty[Any]
        if (eat(']')) return a
        var more = true
        while (more) { a = a :+ value(depth + 1); more = eat(',') }
        if (!eat(']')) throw bad()
        a
      } else if (i < s.length && s.charAt(i) == '"') string()
      else if (s.startsWith("true", i)) word("true", true)
      else if (s.startsWith("false", i)) word("false", false)
      else if (s.startsWith("null", i)) word("null", null)
      else {
        val start = i
        while (i < s.length && "+-0123456789.eE".indexOf(s.charAt(i).toInt) >= 0) i += 1
        val n = s.substring(start, i)
        try {
          if (n.exists(c => c == '.' || c == 'e' || c == 'E') || n.length >= 19) n.toDouble else n.toLong
        } catch { case _: NumberFormatException => throw bad() }
      }
    }
    val v = value(0)
    ws()
    if (i != s.length) throw bad()
    v
  }
}
