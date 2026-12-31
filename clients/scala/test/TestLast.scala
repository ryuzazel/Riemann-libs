import riemann.Riemann

/** Same as last_example.cnr: only the newest record. Run: ./run-test.sh TestLast */
object TestLast {
  val Key    = "ak_XXXX.XXXX"
  val Server = "http://localhost:8080"

  def main(args: Array[String]): Unit = {
    val now = Riemann.last(Key, Server).asInstanceOf[Map[String, Any]]
    def f(k: String) = String.valueOf(now.getOrElse(k, "?"))
    println("newest right now: id=" + f("id") + "  " + f("product") + "  price=" + f("price"))
  }
}
