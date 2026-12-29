# Version numbers

Versions have four parts, such as `0.36.7.1`. Every release adds one to the last part.

- The last two parts each run from 0 to 9. A part that would pass 9 goes back to 0 and adds one to the part in front of it.
- The second part runs from 0 to 99. When it would pass 99 it goes back to 0 and the first part goes up by one.

| Current version | Next version |
|---|---|
| `0.36.7.0` | `0.36.7.1` |
| `0.36.7.9` | `0.36.8.0` |
| `0.36.9.9` | `0.37.0.0` |
| `0.99.9.9` | `1.0.0.0` |

To release, set the new number in both `AssemblyVersion` and `AssemblyFileVersion` in `src/Program.cs`, and tag the release `v` plus the number, such as `v0.36.7.1`.
