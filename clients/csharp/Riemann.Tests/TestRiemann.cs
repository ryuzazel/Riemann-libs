using Riemann;

/// <summary>Medias de preco por sabor.</summary>
static class TestRiemann
{
    const string Key = "ak_XXXX.XXXX";
    const string Server = "http://localhost:8080";

    public static void Run()
    {
        if (Environment.GetEnvironmentVariable("RIEMANN_FETCH") is null)
            Environment.SetEnvironmentVariable("RIEMANN_FETCH", Path.GetFullPath("../../bin/fetch-linux-amd64"));

        var data = Client.Data(Key, Server);
        Console.WriteLine($"rows: {data.GetArrayLength()}");

        foreach (var sabor in new[] { "Pepperoni", "Margherita", "Mussarela" })
        {
            var precos = data.EnumerateArray()
                .Where(r => r.GetProperty("sabor").GetString() == sabor)
                .Select(r => r.GetProperty("preco").GetDouble())
                .ToList();
            if (precos.Count > 0)
                Console.WriteLine($"media {sabor}: {precos.Average():F2}");
        }
    }
}
