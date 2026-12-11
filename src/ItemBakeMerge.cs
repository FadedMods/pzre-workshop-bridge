using System;
using System.Collections.Generic;
using System.IO;
using System.Linq;
using System.Text;
using System.Text.RegularExpressions;

namespace PzreWorkshopBridge
{
    internal static partial class ItemBake
    {
        private static readonly Regex MemberToken = new Regex(
            @"(?<comment>/\*[\s\S]*?\*/|//[^\r\n]*)|""(?:\\.|[^""\\])*""|[{},]", RegexOptions.CultureInvariant);

        private sealed class StagedScript
        {
            public string Path;
            public string Text;
            public readonly List<ScriptEdit> Edits = new List<ScriptEdit>();
        }

        private sealed class ScriptEdit
        {
            public int Start;
            public int End;
            public string Text;
        }

        private sealed class ItemMember
        {
            public string Name;
            public string Value;
            public bool Block;
        }

        private static int MergeDefinitionBodies(IEnumerable<string> paths)
        {
            var files = paths.Select(path => {
                string source = ForkInstall.FileSystemPath(path);
                return new StagedScript { Path = source, Text = File.ReadAllText(source) };
            }).ToArray();
            var groups = files.SelectMany(file => DeclaredItems(file.Text).Select(item => new { File = file, Item = item }))
                .GroupBy(entry => entry.Item.FullName, StringComparer.Ordinal);
            int merged = 0;
            foreach (var group in groups)
            {
                var parts = group.ToArray();
                if (parts.Length < 2)
                    continue;
                var first = parts[0];
                string body = MergeMembers(parts.Select(part => part.File.Text.Substring(part.Item.BodyStart,
                    part.Item.BodyEnd - part.Item.BodyStart)), true);
                first.File.Edits.Add(new ScriptEdit { Start = first.Item.BodyStart, End = first.Item.BodyEnd, Text = body });
                foreach (var part in parts.Skip(1))
                    part.File.Edits.Add(new ScriptEdit { Start = part.Item.Start, End = part.Item.BodyEnd + 1, Text = "" });
                ++merged;
            }
            foreach (var file in files.Where(entry => entry.Edits.Count != 0))
            {
                var result = new StringBuilder(file.Text.Length);
                int position = 0;
                foreach (var edit in file.Edits.OrderBy(entry => entry.Start))
                {
                    result.Append(file.Text, position, edit.Start - position).Append(edit.Text);
                    position = edit.End;
                }
                result.Append(file.Text, position, file.Text.Length - position);
                File.WriteAllText(file.Path, result.ToString(), new UTF8Encoding(false));
            }
            return merged;
        }

        private static ItemMember ReadValue(string text)
        {
            string raw = text.Trim();
            int equals = raw.IndexOf('=');
            return equals < 1 ? new ItemMember { Value = raw } :
                new ItemMember { Name = raw.Substring(0, equals).Trim(), Value = raw.Substring(equals + 1).Trim() };
        }

        private static IEnumerable<ItemMember> ReadMembers(string body)
        {
            body = MemberToken.Replace(body, token => token.Groups["comment"].Success ? "\n" : token.Value);
            var tokens = MemberToken.Matches(body);
            int start = 0;
            for (int i = 0; i < tokens.Count; ++i)
            {
                var token = tokens[i];
                if (token.Value == ",")
                {
                    yield return ReadValue(body.Substring(start, token.Index - start));
                    start = token.Index + 1;
                }
                else if (token.Value == "{")
                {
                    string name = body.Substring(start, token.Index - start).Trim();
                    int depth = 1;
                    int content = token.Index + 1;
                    while (++i < tokens.Count)
                    {
                        string value = tokens[i].Value;
                        if (value == "{") ++depth;
                        else if (value == "}" && --depth == 0) break;
                    }
                    if (i == tokens.Count)
                        throw new IOException("An item override contains an unclosed block.");
                    start = tokens[i].Index + 1;
                    yield return new ItemMember { Name = name, Value = body.Substring(content, start - content - 1), Block = true };
                }
            }
            yield return ReadValue(body.Substring(start));
        }

        private static IEnumerable<string> ListValues(string value)
        {
            return value.Trim('"').Split(';').Select(part => part.Trim()).Where(part => part.Length != 0);
        }

        private static string ComponentName(string header)
        {
            var words = header.Split((char[])null, StringSplitOptions.RemoveEmptyEntries);
            return words.Length == 2 && words[0].Equals("component", StringComparison.OrdinalIgnoreCase)
                ? words[1] : null;
        }

        private static string MergeMembers(IEnumerable<string> bodies, bool item)
        {
            var members = bodies.SelectMany(ReadMembers).ToArray();
            var values = new Dictionary<string, ItemMember>(Paths);
            var components = new Dictionary<string, ItemMember>(StringComparer.Ordinal);
            foreach (var field in members)
            {
                if (field.Name == null)
                    continue;
                string component = field.Block && item ? ComponentName(field.Name) : null;
                if (field.Block && component == null)
                    continue;
                var byName = field.Block ? components : values;
                string key = component ?? field.Name;
                ItemMember previous;
                if (byName.TryGetValue(key, out previous))
                {
                    if (field.Block)
                        field.Value = MergeMembers(new[] { previous.Value, field.Value }, false);
                    else if (item && Paths.Equals(key, "Tags"))
                        field.Value = string.Join(";", ListValues(previous.Value).Concat(ListValues(field.Value)).Distinct(Paths));
                    else if (item && Paths.Equals(key, "EvolvedRecipe"))
                        field.Value = string.Join(";", ListValues(previous.Value).Concat(ListValues(field.Value))
                            .GroupBy(part => part.Split(':')[0], StringComparer.Ordinal).Select(parts => parts.Last()));
                    previous.Value = null;
                }
                byName[key] = field;
            }

            var result = new StringBuilder("\n");
            foreach (var field in members)
            {
                if (field.Value == null || (field.Name == null && field.Value.Length == 0))
                    continue;
                result.Append("        ");
                if (field.Block)
                    result.Append(field.Name).Append(" {").Append(field.Value).Append("}\n");
                else if (field.Name == null)
                    result.Append(field.Value).Append(",\n");
                else
                    result.Append(field.Name).Append(" = ").Append(field.Value).Append(",\n");
            }
            return result.Append("    ").ToString();
        }

        private static string ItemRowName(string row)
        {
            int tab = row.IndexOf('\t');
            return tab > 0 && row[0] != '#' ? row.Substring(0, tab) : null;
        }

        private static int PreserveDefinitionSlots(string path, string[] legacyRows)
        {
            var currentRows = File.ReadAllLines(path);
            var current = currentRows.Select(row => new { Name = ItemRowName(row), Row = row }).Where(entry => entry.Name != null)
                .GroupBy(entry => entry.Name, StringComparer.Ordinal)
                .ToDictionary(group => group.Key, group => group.Select(entry => entry.Row).ToArray(), StringComparer.Ordinal);
            var legacyCounts = legacyRows.Select(ItemRowName).Where(name => name != null)
                .GroupBy(name => name, StringComparer.Ordinal).ToDictionary(group => group.Key, group => group.Count(), StringComparer.Ordinal);
            var consumed = new Dictionary<string, int>(StringComparer.Ordinal);
            var result = new List<string>(legacyRows.Length);
            foreach (string row in legacyRows)
            {
                string name = ItemRowName(row);
                if (name == null)
                {
                    result.Add(row);
                    continue;
                }
                string[] replacements;
                if (!current.TryGetValue(name, out replacements))
                    throw new IOException("Item merging dropped the native definition " + name + ".");
                int index;
                consumed.TryGetValue(name, out index);
                consumed[name] = index + 1;
                result.Add(replacements[replacements.Length == legacyCounts[name] ? index : replacements.Length - 1]);
            }
            // Some native save fields carry their definition slot directly. Keep every previous slot on
            // its original name and update it to the complete definition from the merged item bake.
            result.AddRange(currentRows.Where(row => {
                string name = ItemRowName(row);
                return name != null && !legacyCounts.ContainsKey(name);
            }));
            File.WriteAllLines(path, result, new UTF8Encoding(false));
            return consumed.Values.Sum();
        }
    }
}
