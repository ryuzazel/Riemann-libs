import riemann.Riemann

/** Offline test of every function, against tools/fake-fetch.py (see ../run-offline-tests.sh). */
object TestApi {
  def check(ok: Boolean): Unit = if (!ok) throw new AssertionError()
  def rec(v: Any) = v.asInstanceOf[Map[String, Any]]

  def main(args: Array[String]): Unit = {
    val k = "ak_test.ok"
    check(Riemann.data(k, "s").asInstanceOf[Seq[Any]].size == 2)
    check(Riemann.fetch(k, "s").startsWith("["))
    check(rec(Riemann.last(k, "s"))("id") == 2L)
    var w = Riemann.watch(k, "s", snapshot = true)
    for (t <- Seq("snapshot", "ready", "change", "reset")) check(w.next(5000)("type") == t)
    check(w.next(100)("type") == "idle")
    w.close()
    w = Riemann.watch(k, "s", since = 41)
    check(w.next(5000)("version") == 41L)
    var n = 0
    w.listen { _ => n += 1; n < 2 }
    check(n == 2)
    w.close()
    w = Riemann.watchLast(k, "s")
    Thread.sleep(500) // a slow consumer
    for (_ <- 1 to 2) check(rec(w.latest(200))("id") == 3L)
    w.close()
    try { Riemann.watch("ak_bad.x", "s"); check(false) }
    catch { case e: Riemann.RiemannException => check(e.getMessage.contains("key revoked")) }
    w = Riemann.watch("ak_die.x", "s")
    w.next(5000)
    try { w.next(5000); check(false) }
    catch { case e: Riemann.RiemannException => check(e.getMessage.contains("key revoked")) }
    w.close()
    println("Scala: OK")
  }
}
