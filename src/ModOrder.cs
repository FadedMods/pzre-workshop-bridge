using System;
using System.Collections.Generic;
using System.Linq;

namespace PzreWorkshopBridge
{
    // Sort only the selected closure. A load hint can never install, activate or
    // displace a required mod, even when two authors specify conflicting hints.
    internal static class ModOrder
    {
        internal static string[] Sort(Catalog catalog, IEnumerable<string> selected, List<string> conflicts)
        {
            var mods = catalog.Resolve(selected, WorkshopMod.CanTryRuntime, true);
            var index = mods.Select((mod, i) => new { mod.Id, Index = i })
                .ToDictionary(pair => pair.Id, pair => pair.Index, StringComparer.Ordinal);
            var next = mods.Select(mod => new HashSet<int>()).ToArray();
            var counts = new int[mods.Count];
            for (int i = 0; i < mods.Count; ++i)
                foreach (string required in mods[i].Requires)
                    if (!Catalog.IsEmbedded(mods[i], required) && next[index[required]].Add(i))
                        ++counts[i];

            for (int i = 0; i < mods.Count; ++i)
            {
                int other;
                foreach (string id in mods[i].LoadModAfter)
                    if (index.TryGetValue(id, out other))
                        Hint(other, i, next, counts, mods, conflicts);
                foreach (string id in mods[i].LoadModBefore)
                    if (index.TryGetValue(id, out other))
                        Hint(i, other, next, counts, mods, conflicts);
            }

            var ready = new SortedSet<int>(Enumerable.Range(0, mods.Count).Where(i => counts[i] == 0));
            var order = new List<string>(mods.Count);
            while (ready.Count > 0)
            {
                int first = ready.Min;
                ready.Remove(first);
                order.Add(mods[first].Id);
                foreach (int child in next[first])
                    if (--counts[child] == 0)
                        ready.Add(child);
            }
            if (order.Count != mods.Count)
                throw new InvalidOperationException("Load order contains a cycle.");
            return order.ToArray();
        }

        private static void Hint(int before, int after, HashSet<int>[] next, int[] counts,
            List<WorkshopMod> mods, List<string> conflicts)
        {
            if (next[before].Contains(after))
                return;
            var queue = new Stack<int>();
            var visited = new HashSet<int>();
            queue.Push(after);
            while (queue.Count != 0)
            {
                int node = queue.Pop();
                if (node == before)
                {
                    conflicts.Add("Skipped conflicting rule to load " + mods[before].Id + " before " + mods[after].Id + ".");
                    return;
                }
                if (visited.Add(node))
                    foreach (int child in next[node])
                        queue.Push(child);
            }
            next[before].Add(after);
            ++counts[after];
        }
    }
}
