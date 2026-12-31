using Riemann;

/// <summary>Same as last_example.cnr: only the newest record.</summary>
static class TestLast
{
    const string Key = "ak_XXXX.XXXX";
    const string Server = "http://localhost:8080";

    public static void Run()
    {
        var now = Client.Last(Key, Server);
        string F(string k) => now.TryGetProperty(k, out var v) ? v.ToString() : "?";
        Console.WriteLine($"newest right now: id={F("id")}  {F("product")}  price={F("price")}");
    }
}
