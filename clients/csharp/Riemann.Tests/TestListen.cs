using System.Text.Json;
using Riemann;

/// <summary>Same as watch_example.cnr. RIEMANN_MAX_EVENTS=N stops after N events.</summary>
static class TestListen
{
    const string Key = "ak_XXXX.XXXX";
    const string Server = "http://localhost:8080";

    static void Print(string label, JsonElement r)
    {
        string F(string k) => r.TryGetProperty(k, out var v) ? v.ToString() : "?";
        Console.WriteLine($"  {label} id={F("id")}  {F("product")}  price={F("price")}");
    }

    public static void Run()
    {
        var left = int.TryParse(Environment.GetEnvironmentVariable("RIEMANN_MAX_EVENTS"), out var m) ? m : 0;
        using var w = Client.Watch(Key, Server);
        Console.WriteLine("subscribed, waiting for changes...");
        w.Listen(ev =>
        {
            var type = ev.GetProperty("type").GetString();
            if (type == "change")
            {
                var up = ev.GetProperty("upsert");
                var gone = ev.GetProperty("removed");
                Console.WriteLine($"version {ev.GetProperty("version")}: {up.GetArrayLength()} new/changed, {gone.GetArrayLength()} removed");
                foreach (var r in up.EnumerateArray()) Print("NEW/CHANGED ", r);
                foreach (var r in gone.EnumerateArray()) Print("REMOVED     ", r);
            }
            if (type == "reset") Console.WriteLine("the data was replaced as a whole: download again if you need it");
            return left == 0 || --left > 0; // false stops listening
        });
    }
}
