using System;
using System.IO;
using System.Reflection;
using System.Text;

internal static class OfflineMaintenance {
    static int Main(string[] args) {
        try {
            Console.OutputEncoding = new UTF8Encoding(false);
            var engine = Assembly.LoadFile(Path.GetFullPath(args[0])).GetType("Age2InstallEngine", true);
            var result = engine.GetMethod(args[1]).Invoke(null, new object[] {
                args[2], args[3], args[4], (Action<string>)delegate {}
            });
            Console.WriteLine(File.ReadAllText((string)result));
            return 0;
        } catch (Exception error) {
            Console.Error.WriteLine((error.InnerException ?? error).ToString());
            return 1;
        }
    }
}
