import riemann.Riemann

/** Same as watch_example.cnr. RIEMANN_MAX_EVENTS=N stops after N events. Run: ./run-test.sh TestListen */
object TestListen {
  val Key    = "ak_XXXX.XXXX"
  val Server = "http://localhost:8080"

  def show(label: String, record: Any): Unit = {
    val r = record.asInstanceOf[Map[String, Any]]
    def f(k: String) = String.valueOf(r.getOrElse(k, "?"))
    println("  " + label + " id=" + f("id") + "  " + f("product") + "  price=" + f("price"))
  }

  def main(args: Array[String]): Unit = {
    var left = Option(System.getenv("RIEMANN_MAX_EVENTS")).map(_.toInt).getOrElse(0)
    val w = Riemann.watch(Key, Server)
    try {
      println("subscribed, waiting for changes...")
      w.listen { ev =>
        if (ev("type") == "change") {
          val up = ev("upsert").asInstanceOf[Seq[Any]]
          val gone = ev("removed").asInstanceOf[Seq[Any]]
          println("version " + ev("version") + ": " + up.size + " new/changed, " + gone.size + " removed")
          up.foreach(show("NEW/CHANGED ", _))
          gone.foreach(show("REMOVED     ", _))
        }
        if (ev("type") == "reset") println("the data was replaced as a whole: download again if you need it")
        if (left == 0) true else { left -= 1; left > 0 } // false stops listening
      }
    } finally w.close()
  }
}
