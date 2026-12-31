using Riemann;

/// <summary>Offline test of every function, against tools/fake-fetch.py (see ../../run-offline-tests.sh).</summary>
static class TestApi
{
    static void Check(bool ok) { if (!ok) throw new InvalidOperationException("check failed"); }

    static void Fails(Action a)
    {
        try { a(); }
        catch (RiemannException e) { Check(e.Message.Contains("key revoked")); return; }
        Check(false);
    }

    public static void Run()
    {
        const string k = "ak_test.ok";
        Check(Client.Data(k, "s").GetArrayLength() == 2);
        Check(Client.Fetch(k, "s").StartsWith("["));
        Check(Client.Last(k, "s").GetProperty("id").GetInt32() == 2);
        using (var w = Client.Watch(k, "s", snapshot: true))
        {
            foreach (var t in new[] { "snapshot", "ready", "change", "reset" }) Check(w.Next(5000).GetProperty("type").GetString() == t);
            Check(w.Next(100).GetProperty("type").GetString() == "idle");
        }
        using (var w = Client.Watch(k, "s", since: 41))
        {
            Check(w.Next(5000).GetProperty("version").GetInt32() == 41);
            var n = 0;
            w.Listen(_ => ++n < 2);
            Check(n == 2);
        }
        using (var w = Client.WatchLast(k, "s"))
        {
            Thread.Sleep(500); // a slow consumer
            for (var i = 0; i < 2; i++) Check(w.Latest(200).GetProperty("id").GetInt32() == 3);
        }
        Fails(() => Client.Watch("ak_bad.x", "s"));
        using (var w = Client.Watch("ak_die.x", "s"))
        {
            w.Next(5000);
            Fails(() => w.Next(5000));
        }
        Console.WriteLine("C#: OK");
    }
}
