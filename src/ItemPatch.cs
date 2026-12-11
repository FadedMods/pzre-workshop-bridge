using System;
using System.Collections.Generic;
using System.Globalization;
using System.IO;
using System.Linq;
using System.Text;
using System.Text.RegularExpressions;

namespace PzreWorkshopBridge
{
    internal sealed class ItemWeight
    {
        public string Item { get; set; }
        public decimal Weight { get; set; }
    }

    // Accept a complete file of literal item changes. Workshop Lua never runs in the installer.
    internal sealed class PatchReader
    {
        private const string Number = @"[+-]?(?:[0-9]+(?:\.[0-9]*)?|\.[0-9]+)(?:[eE][+-]?[0-9]+)?";
        private const string Identifier = @"[A-Za-z_][A-Za-z0-9_]*";
        private const string Quote = @"(?:""[^""\\\r\n]*""|'[^'\\\r\n]*')";
        private const string Punctuation = @"[(){}:.,=;]";
        private const string Token = Quote + "|" + Number + "|" + Identifier + "|" + Punctuation;
        private static readonly Regex LuaLex = Lexer(@"--(?:\[\[[\s\S]*?\]\]|(?!\[)[^\r\n]*)");
        private static readonly Regex ScriptLex = Lexer(@"//[^\r\n]*|/\*[\s\S]*?\*/");
        private static readonly Regex Id = new Regex(@"\A" + Identifier + @"\z");
        private static readonly Regex WeightParam = new Regex(@"\AWeight\s*=\s*(" + Number + @")\s*\z");

        private readonly List<string> tokens;
        private int index;

        private PatchReader(List<string> tokens)
        {
            this.tokens = tokens;
        }

        private static Regex Lexer(string comments)
        {
            return new Regex(@"\G(?:(?:\s+|" + comments + @")|(?<token>" + Token + "))",
                RegexOptions.CultureInvariant, TimeSpan.FromSeconds(1));
        }

        internal static bool TryRead(string text, bool lua, out List<ItemWeight> changes)
        {
            changes = new List<ItemWeight>();
            var tokens = new List<string>();
            Regex lexer = lua ? LuaLex : ScriptLex;
            try
            {
                for (int position = 0; position < text.Length;)
                {
                    Match match = lexer.Match(text, position);
                    if (!match.Success)
                        return false;
                    if (match.Groups["token"].Success)
                        tokens.Add(match.Groups["token"].Value);
                    position += match.Length;
                }

                var reader = new PatchReader(tokens);
                if (lua)
                    reader.ReadLua(changes);
                else
                    reader.ReadScript(changes);
                return reader.End;
            }
            catch (FormatException)
            {
                return false;
            }
            catch (RegexMatchTimeoutException)
            {
                return false;
            }
        }

        private bool End { get { return index == tokens.Count; } }
        private bool At(string token) { return !End && tokens[index] == token; }

        private bool Take(string token)
        {
            if (!At(token))
                return false;
            index++;
            return true;
        }

        private string Next()
        {
            if (End)
                throw new FormatException();
            return tokens[index++];
        }

        private void Expect(params string[] expected)
        {
            foreach (string token in expected)
                if (!Take(token))
                    throw new FormatException();
        }

        private string StringLiteral()
        {
            string token = Next();
            if (token[0] != '"' && token[0] != '\'')
                throw new FormatException();
            return token.Substring(1, token.Length - 2);
        }

        private static ItemWeight Change(string item, string value)
        {
            decimal weight;
            if (!Id.IsMatch(item) || !decimal.TryParse(value, NumberStyles.Float, CultureInfo.InvariantCulture, out weight) ||
                weight < 0)
                throw new FormatException();
            return new ItemWeight { Item = item, Weight = weight };
        }

        private void ReadLua(List<ItemWeight> changes)
        {
            bool onBoot = Take("Events");
            if (onBoot)
                Expect(".", "OnGameBoot", ".", "Add", "(", "function", "(", ")");

            while (!End && !(onBoot && At("end")))
            {
                if (Take(";"))
                    continue;
                Expect("getScriptManager", "(", ")", ":");
                string getter = Next();
                if (getter != "FindItem" && getter != "getItem")
                    throw new FormatException();
                Expect("(");
                string item = StringLiteral();
                if (!item.StartsWith("Base.", StringComparison.Ordinal))
                    throw new FormatException();
                Expect(")", ":");
                string method = Next();
                Expect("(");
                string weight;
                if (method == "setActualWeight")
                    weight = Next();
                else if (method == "DoParam")
                {
                    string parameter = StringLiteral();
                    if (parameter == "Weight" && Take(","))
                        weight = StringLiteral();
                    else
                    {
                        Match match = WeightParam.Match(parameter);
                        if (!match.Success)
                            throw new FormatException();
                        weight = match.Groups[1].Value;
                    }
                }
                else
                    throw new FormatException();
                Expect(")");
                changes.Add(Change(item.Substring("Base.".Length), weight));
            }

            if (onBoot)
            {
                Expect("end", ")");
                Take(";");
            }
        }

        private void ReadScript(List<ItemWeight> changes)
        {
            while (!End)
            {
                Expect("module", "Base", "{");
                while (!Take("}"))
                {
                    Expect("item");
                    string item = Next();
                    Expect("{", "Weight", "=");
                    changes.Add(Change(item, Next()));
                    Take(",");
                    Expect("}");
                }
            }
        }
    }

    internal static class ItemData
    {
        private static readonly UTF8Encoding Utf8 = new UTF8Encoding(false, true);

        internal static byte[] Apply(byte[] original, IEnumerable<WorkshopMod> mods)
        {
            var weights = CollectWeights(mods);
            if (weights.Count == 0)
                throw new InvalidOperationException("Select a mod with at least one item weight change.");

            var lines = Utf8.GetString(original).Split('\n');
            if (!lines[0].TrimStart('\ufeff').StartsWith("# name, kind, category, weight, icon, display name, fields",
                StringComparison.Ordinal))
                throw new InvalidDataException("The fork item table format is unrecognized.");

            var found = new HashSet<string>(StringComparer.Ordinal);
            for (int i = 1; i < lines.Length; i++)
            {
                int tab = lines[i].IndexOf('\t');
                if (tab < 1)
                    continue;
                string item = lines[i].Substring(0, tab);
                ItemWeight patch;
                if (!weights.TryGetValue(item, out patch))
                    continue;

                var columns = lines[i].Split('\t');
                decimal baseline;
                if (columns.Length < 6 || !decimal.TryParse(columns[3], NumberStyles.Float, CultureInfo.InvariantCulture,
                    out baseline) || !found.Add(item))
                    throw new InvalidDataException("Ambiguous or malformed native item " + item + ".");
                columns[3] = patch.Weight.ToString("0.############################", CultureInfo.InvariantCulture);
                lines[i] = string.Join("\t", columns);
            }
            var missing = weights.Keys.Where(item => !found.Contains(item)).ToArray();
            if (missing.Length > 0)
                throw new InvalidOperationException("Items missing from the fork: " + string.Join(", ", missing) + ".");
            return Utf8.GetBytes(string.Join("\n", lines));
        }

        private static Dictionary<string, ItemWeight> CollectWeights(IEnumerable<WorkshopMod> mods)
        {
            var weights = new Dictionary<string, ItemWeight>(StringComparer.Ordinal);
            var owners = new Dictionary<string, string>(StringComparer.Ordinal);
            foreach (var mod in mods)
                foreach (var change in mod.Changes)
                {
                    ItemWeight earlier;
                    if (weights.TryGetValue(change.Item, out earlier) && earlier.Weight != change.Weight)
                        throw new InvalidOperationException("Conflicting weights for " + change.Item + " in " +
                            owners[change.Item] + " and " + mod.Id + ".");
                    weights[change.Item] = change;
                    owners[change.Item] = mod.Id;
                }
            return weights;
        }
    }
}
