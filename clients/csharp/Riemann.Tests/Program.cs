// Run (inside csharp/Riemann.Tests/):  dotnet run -- [riemann|last|listen|api]
var test = args.Length > 0 ? args[0] : "riemann";
try
{
    switch (test)
    {
        case "riemann": TestRiemann.Run(); break;
        case "last": TestLast.Run(); break;
        case "listen": TestListen.Run(); break;
        case "api": TestApi.Run(); break;
        default: Console.Error.WriteLine("use: riemann | last | listen | api"); return 2;
    }
    return 0;
}
catch (Riemann.RiemannException e)
{
    Console.Error.WriteLine($"error: {e.Message}");
    return 1;
}
