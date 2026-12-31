import riemann.Riemann

/** Medias de preco por sabor. Run: ./run-test.sh TestRiemann */
object TestRiemann {
  val Key    = "ak_XXXX.XXXX"
  val Server = "http://localhost:8080"

  def main(args: Array[String]): Unit = {
    System.setProperty("riemann.fetch", "../bin/fetch-linux-amd64")

    val data = Riemann.data(Key, Server).asInstanceOf[Seq[Map[String, Any]]]
    println("rows: " + data.size)

    for (sabor <- Seq("Pepperoni", "Margherita", "Mussarela")) {
      val precos = data.filter(_.get("sabor").contains(sabor)).map(_("preco").asInstanceOf[Number].doubleValue)
      if (precos.nonEmpty) println(f"media $sabor: ${precos.sum / precos.size}%.2f")
    }
  }
}
