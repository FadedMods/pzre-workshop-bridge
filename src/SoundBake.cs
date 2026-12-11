using System;
using System.Collections.Generic;
using System.ComponentModel;
using System.Diagnostics;
using System.Globalization;
using System.IO;
using System.Linq;
using System.Security.Cryptography;
using System.Text;
using System.Text.RegularExpressions;

namespace PzreWorkshopBridge
{
    internal static class SoundBake
    {
        private const string RegistryFile = "sounds.txt";
        private const string DesignFile = "design.txt";
        private const string MixerFile = "mixer.txt";
        private const string PackFile = "ZomboidSoundMP.spak.cbor";
        private const int WorkshopBank = 1;
        private const int MixRate = 48000;
        private static readonly StringComparer Paths = StringComparer.OrdinalIgnoreCase;
        private static readonly Encoding Utf8 = new UTF8Encoding(false, true);
        private static readonly CultureInfo Culture = CultureInfo.InvariantCulture;
        private static readonly Regex ScriptToken = new Regex(
            @"/\*[\s\S]*?\*/|//[^\r\n]*|""(?:\\.|[^""\\\r\n])*""|[{},=]|[^\s{},=]+",
            RegexOptions.CultureInvariant);

        private sealed class Definition
        {
            internal readonly string Name;
            internal readonly Dictionary<string, string> Fields = new Dictionary<string, string>(Paths);
            internal readonly List<Dictionary<string, string>> Clips = new List<Dictionary<string, string>>();
            internal Definition(string name) { Name = name; }
        }

        private sealed class Event
        {
            internal int Index;
            internal string Path;
            internal long Frames;
            internal bool Spatial;
            internal bool OneShot;
            internal double MinDistance;
            internal double MaxDistance;
        }

        private sealed class Sample
        {
            internal string File;
            internal int BankIndex = -1;
            internal int Rate;
            internal int Channels;
            internal int Frames;
            internal long Bytes;
            internal byte[] Digest;
        }

        private sealed class Clip
        {
            internal Sample Sample;
            internal Event Event;
            internal double Volume;
            internal double Pitch;
            internal double MinDistance;
            internal double MaxDistance;
            internal long Frames {
                get {
                    double frames = Sample == null ? Event.Frames : (double)Sample.Frames * MixRate / Sample.Rate;
                    return (long)Math.Min(int.MaxValue, Math.Ceiling(frames / Pitch));
                }
            }
            internal string Instrument {
                get {
                    return Sample == null ? "event " + Event.Index.ToString(Culture) :
                        "wave " + WorkshopBank.ToString(Culture) + " " + Sample.BankIndex.ToString(Culture);
                }
            }
        }

        private sealed class SoundTables
        {
            internal byte[] Registry;
            internal byte[] Design;
            internal byte[] Mixer;
            internal string Pack;
            internal int NextTrack;
            internal int NextInstrument;
            internal int NextEvent;
            internal readonly Dictionary<string, Event> Events = new Dictionary<string, Event>(Paths);
            internal readonly Dictionary<string, int> Buses = new Dictionary<string, int>(Paths);
        }

        private sealed class Pack
        {
            internal long ClipsOffset;
            internal long ClipsBytes;
            internal string IndexText;
            internal int NextIndex;
            internal byte[] Digest;
        }

        private sealed class PreparedSound
        {
            internal Definition Definition;
            internal readonly List<Clip> Clips = new List<Clip>();
        }

        private sealed class Overlay
        {
            internal readonly StringBuilder Registry = new StringBuilder();
            internal readonly StringBuilder Design = new StringBuilder();
            internal readonly StringBuilder Mixer = new StringBuilder();
            internal readonly List<Sample> Samples = new List<Sample>();
            internal readonly List<PreparedSound> Sounds = new List<PreparedSound>();
            internal int Partial;
            internal int MissingEvents;
            internal int MissingFiles;
            internal int UnsupportedAudio;
            internal int Empty;
            internal int Converted;
        }

        internal static bool IsInput(string path)
        {
            path = path.Replace('/', '\\');
            return IsScript(path) || path.StartsWith(@"media\sound\", StringComparison.OrdinalIgnoreCase);
        }

        internal static string[] Prepare(string fork, string runtime, IEnumerable<WorkshopMod> mods, out string message)
        {
            message = null;
            string stage = null;
            try
            {
                var media = new Dictionary<string, string>(Paths);
                var definitions = new Dictionary<string, Definition>(StringComparer.Ordinal);
                foreach (var mod in mods)
                {
                    foreach (var file in (mod.SoundSources ?? new KeyValuePair<string, string>[0])
                        .OrderBy(entry => entry.Key, Paths))
                    {
                        string path = file.Key.Replace('/', '\\');
                        if (IsScript(path))
                        {
                            foreach (var sound in ReadDefinitions(File.ReadAllText(file.Value)))
                                definitions[sound.Name] = sound;
                        }
                        else
                            media[path] = file.Value;
                    }
                }
                if (definitions.Count == 0)
                    return new string[0];

                SoundTables stock = ReadSoundTables(Path.Combine(fork, "data", "sound"));
                stage = Path.Combine(runtime, "baked", ".sound-" + Guid.NewGuid().ToString("N"));
                var overlay = BuildOverlay(definitions.Values, media, stock, new VorbisEncoder(runtime));
                message = Status(overlay, definitions.Count);
                if (overlay.Sounds.Count == 0)
                    return new string[0];

                Pack pack = overlay.Samples.Count == 0 ? null : ReadPack(stock.Pack);
                if (pack != null)
                    AssignSamples(overlay, pack);
                BuildDesign(overlay, stock);

                string key = Fingerprint(stock, overlay, pack);
                string destination = Path.Combine(runtime, "baked", key);
                string[] files = Files(overlay);
                if (!BakeCache.Complete(destination, files))
                {
                    Directory.CreateDirectory(stage);
                    // audio_load keeps the first qualifying alias for each name.
                    WriteOverlay(stock.Registry, Path.Combine(stage, RegistryFile), overlay.Registry, true);
                    if (overlay.Design.Length != 0)
                    {
                        WriteOverlay(stock.Design, Path.Combine(stage, DesignFile), overlay.Design, false);
                        if (overlay.Mixer.Length != 0)
                            WriteOverlay(stock.Mixer, Path.Combine(stage, MixerFile), overlay.Mixer, false);
                    }
                    if (pack != null)
                        WritePack(stock.Pack, Path.Combine(stage, PackFile), pack, overlay.Samples, key);
                    File.WriteAllBytes(Path.Combine(stage, ".ready"), new byte[] { 1 });
                    try { Directory.Move(stage, destination); }
                    catch (IOException) {
                        if (!BakeCache.Complete(destination, files))
                            throw;
                    }
                }
                return files.Select(name => "asset\tdata/sound/" + name +
                    "\tworkshop-bridge/runtime/baked/" + key + "/" + name).ToArray();
            }
            catch (IOException error)
            {
                message = "Sound conversion failed. " + error.Message;
                return new string[0];
            }
            catch (UnauthorizedAccessException error)
            {
                message = "Sound conversion failed. " + error.Message;
                return new string[0];
            }
            catch (InvalidDataException error)
            {
                message = "Sound conversion failed. " + error.Message;
                return new string[0];
            }
            catch (DecoderFallbackException error)
            {
                message = "Sound input could not be read as UTF-8. " + error.Message;
                return new string[0];
            }
            catch (OverflowException)
            {
                message = "The sound selection exceeds the fork's supported index or sample sizes.";
                return new string[0];
            }
            finally
            {
                if (stage != null && Directory.Exists(stage))
                {
                    try { Directory.Delete(stage, true); }
                    catch (IOException) { }
                    catch (UnauthorizedAccessException) { }
                }
            }
        }

        private static bool IsScript(string path)
        {
            return path.StartsWith(@"media\scripts\", StringComparison.OrdinalIgnoreCase) &&
                path.EndsWith(".txt", StringComparison.OrdinalIgnoreCase);
        }

        private static IEnumerable<Definition> ReadDefinitions(string text)
        {
            if (text.IndexOf("sound", StringComparison.OrdinalIgnoreCase) < 0)
                yield break;
            text = ScriptToken.Replace(text, match =>
                match.Value.StartsWith("//", StringComparison.Ordinal) || match.Value.StartsWith("/*", StringComparison.Ordinal)
                    ? new string(match.Value.Select(ch => ch == '\n' || ch == '\r' ? ch : ' ').ToArray()) : match.Value);
            Match[] tokens = ScriptToken.Matches(text).Cast<Match>().ToArray();
            for (int i = 0; i + 2 < tokens.Length; ++i)
            {
                if (!tokens[i].Value.Equals("sound", StringComparison.OrdinalIgnoreCase) || tokens[i + 2].Value != "{")
                    continue;
                string name = Unquote(tokens[i + 1].Value);
                if (name.Length == 0 || name.Any(ch => char.IsWhiteSpace(ch) || char.IsControl(ch) || ch == '#'))
                    continue;
                var definition = new Definition(name);
                i += 3;
                ReadProperties(text, tokens, ref i, definition.Fields, definition.Clips);
                --i;
                yield return definition;
            }
        }

        private static void ReadProperties(string text, Match[] tokens, ref int index, Dictionary<string, string> fields,
            List<Dictionary<string, string>> clips)
        {
            while (index < tokens.Length)
            {
                string token = tokens[index].Value;
                if (token == "}")
                {
                    ++index;
                    return;
                }
                if (token.Equals("clip", StringComparison.OrdinalIgnoreCase) && clips != null &&
                    index + 1 < tokens.Length && tokens[index + 1].Value == "{")
                {
                    var clip = new Dictionary<string, string>(Paths);
                    clips.Add(clip);
                    index += 2;
                    ReadProperties(text, tokens, ref index, clip, null);
                }
                else if (index + 1 < tokens.Length && tokens[index + 1].Value == "=")
                {
                    int start = tokens[index + 1].Index + 1;
                    index += 2;
                    while (index < tokens.Length && tokens[index].Value != "," && tokens[index].Value != "}" &&
                        tokens[index].Value != "{" && (index + 1 == tokens.Length ||
                            (tokens[index + 1].Value != "=" && tokens[index + 1].Value != "{")))
                        ++index;
                    int end = index == tokens.Length ? text.Length : tokens[index].Index;
                    fields[token] = Unquote(text.Substring(start, end - start).Trim());
                }
                else
                    ++index;
            }
        }

        private static string Unquote(string value)
        {
            return value.Length > 1 && value[0] == '"' && value[value.Length - 1] == '"'
                ? value.Substring(1, value.Length - 2) : value;
        }

        private static string Field(Dictionary<string, string> fields, string key, string fallback = "")
        {
            string value;
            return fields.TryGetValue(key, out value) ? value : fallback;
        }

        private static double Number(Dictionary<string, string> fields, string key, double fallback)
        {
            double value;
            return double.TryParse(Field(fields, key), NumberStyles.Float, Culture, out value) &&
                !double.IsInfinity(value) && !double.IsNaN(value) ? value : fallback;
        }

        private static bool Flag(Dictionary<string, string> fields, string key, bool fallback)
        {
            bool value;
            return bool.TryParse(Field(fields, key), out value) ? value : fallback;
        }

        private static string Number(double value)
        {
            return value.ToString("G9", Culture);
        }

        private static SoundTables ReadSoundTables(string directory)
        {
            var tables = new SoundTables {
                Registry = File.ReadAllBytes(Path.Combine(directory, RegistryFile)),
                Design = File.ReadAllBytes(Path.Combine(directory, DesignFile)),
                Mixer = File.ReadAllBytes(Path.Combine(directory, MixerFile)),
                Pack = Path.Combine(directory, PackFile)
            };
            foreach (string line in Lines(tables.Design))
            {
                if (!line.StartsWith("track ", StringComparison.Ordinal) && !line.StartsWith("inst ", StringComparison.Ordinal) &&
                    !line.StartsWith("event ", StringComparison.Ordinal))
                    continue;
                string[] values = Words(line);
                int index;
                if (values.Length < 2 || !int.TryParse(values[1], NumberStyles.None, Culture, out index))
                    throw new InvalidDataException("The fork sound design has an invalid record index.");
                switch (values[0])
                {
                    case "track": tables.NextTrack = Math.Max(tables.NextTrack, checked(index + 1)); break;
                    case "inst": tables.NextInstrument = Math.Max(tables.NextInstrument, checked(index + 1)); break;
                    case "event":
                        tables.NextEvent = Math.Max(tables.NextEvent, checked(index + 1));
                        if (values.Length != 11)
                            throw new InvalidDataException("The fork sound design event format is unsupported.");
                        long frames;
                        double min, max;
                        if (!long.TryParse(values[7], NumberStyles.Integer, Culture, out frames) ||
                            !double.TryParse(values[5], NumberStyles.Float, Culture, out min) ||
                            !double.TryParse(values[6], NumberStyles.Float, Culture, out max))
                            throw new InvalidDataException("The fork sound event metadata is unsupported.");
                        tables.Events[values[2]] = new Event {
                            Path = values[2], Index = index, Frames = Math.Max(0, frames),
                            Spatial = values[3] == "1", OneShot = values[4] == "1", MinDistance = min, MaxDistance = max
                        };
                        break;
                }
            }
            foreach (string line in Lines(tables.Mixer).Where(entry => entry.StartsWith("bus ", StringComparison.Ordinal)))
            {
                string[] values = Words(line);
                int index;
                if (values.Length >= 5 && int.TryParse(values[1], NumberStyles.None, Culture, out index))
                    tables.Buses[values[2]] = index;
            }
            if (tables.NextTrack == 0 || tables.NextInstrument == 0 || tables.NextEvent == 0)
                throw new InvalidDataException("The fork sound design contains no native audio catalog.");
            return tables;
        }

        private static IEnumerable<string> Lines(byte[] bytes)
        {
            using (var reader = new StringReader(Utf8.GetString(bytes)))
                for (string line = reader.ReadLine(); line != null; line = reader.ReadLine())
                    yield return line;
        }

        private static Overlay BuildOverlay(IEnumerable<Definition> definitions, Dictionary<string, string> media,
            SoundTables stock, VorbisEncoder encoder)
        {
            var overlay = new Overlay();
            var decoded = new Dictionary<string, Sample>(Paths);
            foreach (var definition in definitions.OrderBy(sound => sound.Name, StringComparer.Ordinal))
            {
                var sound = new PreparedSound { Definition = definition };
                foreach (var fields in definition.Clips)
                {
                    var clip = ResolveClip(fields, media, stock, decoded, overlay, encoder);
                    if (clip != null)
                        sound.Clips.Add(clip);
                }
                if (definition.Clips.Count == 0)
                    ++overlay.Empty;
                if (sound.Clips.Count == 0)
                    continue;
                if (sound.Clips.Count < definition.Clips.Count)
                    ++overlay.Partial;
                overlay.Sounds.Add(sound);
            }
            return overlay;
        }

        private static Clip ResolveClip(Dictionary<string, string> fields, Dictionary<string, string> media,
            SoundTables stock, Dictionary<string, Sample> decoded, Overlay overlay, VorbisEncoder encoder)
        {
            string eventName = Field(fields, "event");
            string fileName = Field(fields, "file");
            Event selectedEvent = null;
            Sample sample = null;
            if (eventName.Length != 0)
            {
                eventName = eventName.Replace('\\', '/');
                string path = eventName.StartsWith("event:/", StringComparison.OrdinalIgnoreCase)
                    ? eventName : "event:/" + eventName.TrimStart('/');
                stock.Events.TryGetValue(path, out selectedEvent);
            }
            if (selectedEvent == null)
            {
                if (fileName.Length == 0)
                {
                    if (eventName.Length == 0) ++overlay.Empty;
                    else ++overlay.MissingEvents;
                    return null;
                }
                string source;
                if (!media.TryGetValue(MediaPath(fileName), out source) || !File.Exists(source))
                {
                    ++overlay.MissingFiles;
                    return null;
                }
                if (!decoded.TryGetValue(source, out sample))
                {
                    try { sample = ReadVorbis(source); }
                    catch (IOException) { sample = null; }
                    catch (UnauthorizedAccessException) { sample = null; }
                    if (sample == null)
                    {
                        sample = encoder.Convert(source);
                        if (sample != null)
                            ++overlay.Converted;
                    }
                    decoded.Add(source, sample);
                    if (sample != null)
                        overlay.Samples.Add(sample);
                }
                if (sample == null)
                {
                    ++overlay.UnsupportedAudio;
                    return null;
                }
            }
            double min = Math.Max(0, Number(fields, "distanceMin", selectedEvent == null ? 10 : selectedEvent.MinDistance));
            double max = Math.Max(min, Number(fields, "distanceMax", selectedEvent == null ? 10 : selectedEvent.MaxDistance));
            return new Clip {
                Event = selectedEvent, Sample = sample,
                Volume = Math.Min(float.MaxValue, Math.Max(0, Number(fields, "volume", 1))),
                Pitch = Math.Min(float.MaxValue, Math.Max(float.Epsilon, Number(fields, "pitch", 1))),
                MinDistance = Math.Min(float.MaxValue, min), MaxDistance = Math.Min(float.MaxValue, max)
            };
        }

        private static string MediaPath(string file)
        {
            string path = file.Replace('/', '\\').Trim();
            if (path.StartsWith(@"sound\", StringComparison.OrdinalIgnoreCase))
                path = @"media\" + path;
            if (!path.StartsWith(@"media\sound\", StringComparison.OrdinalIgnoreCase))
                return "";
            if (path.Split('\\').Any(segment => segment == "." || segment == ".." || segment.Length == 0))
                return "";
            return path;
        }

        private sealed class VorbisEncoder
        {
            private const string Options = "-nostdin -hide_banner -loglevel error -map 0:a:0 -map_metadata -1 " +
                "-vn -sn -dn -threads 1 -c:a libvorbis -q:a 5 -ar 48000 -flags:a +bitexact -fflags +bitexact -f ogg";
            private static readonly HashSet<string> Formats = new HashSet<string>(new[] {
                ".ogg", ".oga", ".opus", ".wav", ".flac", ".mp3", ".aif", ".aiff", ".m4a"
            }, Paths);
            private readonly string cache;
            private bool searched;
            private string executable;
            private string encoderHash;

            internal VorbisEncoder(string runtime)
            {
                cache = Path.Combine(runtime, "baked", ".sound-media");
            }

            internal Sample Convert(string source)
            {
                if (!Formats.Contains(Path.GetExtension(source)))
                    return null;
                string temporary = null;
                try
                {
                    if (!searched)
                    {
                        searched = true;
                        executable = FindEncoder();
                        if (executable != null)
                            using (var input = File.OpenRead(executable))
                            using (var sha = SHA256.Create())
                                encoderHash = Hex(sha.ComputeHash(input));
                    }
                    if (encoderHash == null)
                        return null;
                    using (var input = File.OpenRead(source))
                    using (var sha = SHA256.Create())
                    {
                        string inputHash = Hex(sha.ComputeHash(input));
                        byte[] identity = Utf8.GetBytes("PZRE-sound-encode-1\n" + Options + "\n" + encoderHash + "\n" + inputHash);
                        string key = Hex(sha.ComputeHash(identity));
                        string destination = Path.Combine(cache, key + ".ogg");
                        if (File.Exists(destination))
                            return ReadVorbis(destination);
                        Directory.CreateDirectory(cache);
                        temporary = Path.Combine(cache, key + "-" + Guid.NewGuid().ToString("N") + ".ogg");
                        if (!Encode(source, temporary))
                            return null;
                        var encoded = ReadVorbis(temporary);
                        if (encoded == null)
                            return null;
                        try { File.Move(temporary, destination); }
                        catch (IOException) {
                            if (!File.Exists(destination))
                                throw;
                            return ReadVorbis(destination);
                        }
                        encoded.File = destination;
                        return encoded;
                    }
                }
                catch (IOException) { return null; }
                catch (UnauthorizedAccessException) { return null; }
                catch (Win32Exception) { return null; }
                finally
                {
                    if (temporary != null && File.Exists(temporary))
                    {
                        try { File.Delete(temporary); }
                        catch (IOException) { }
                        catch (UnauthorizedAccessException) { }
                    }
                }
            }

            private bool Encode(string source, string target)
            {
                var start = new ProcessStartInfo(executable) {
                    Arguments = "-i \"" + source + "\" " + Options + " \"" + target + "\"",
                    UseShellExecute = false,
                    CreateNoWindow = true
                };
                using (Process process = Process.Start(start))
                {
                    if (process == null)
                        return false;
                    if (!process.WaitForExit(60000))
                    {
                        try { process.Kill(); }
                        catch (InvalidOperationException) { }
                        process.WaitForExit(5000);
                        return false;
                    }
                    return process.ExitCode == 0 && File.Exists(target);
                }
            }

            private static string FindEncoder()
            {
                string explicitPath = Environment.GetEnvironmentVariable("PZRE_FFMPEG");
                if (!string.IsNullOrWhiteSpace(explicitPath) && Path.IsPathRooted(explicitPath) && File.Exists(explicitPath))
                    return explicitPath;
                foreach (string entry in (Environment.GetEnvironmentVariable("PATH") ?? "").Split(Path.PathSeparator))
                {
                    string folder = entry.Trim().Trim('"');
                    if (!Path.IsPathRooted(folder))
                        continue;
                    string candidate = Path.Combine(folder, "ffmpeg.exe");
                    if (File.Exists(candidate))
                        return candidate;
                }
                string python = Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData),
                    "Programs", "Python");
                if (Directory.Exists(python))
                {
                    foreach (string folder in Directory.GetDirectories(python, "Python*").OrderByDescending(path => path, Paths))
                    {
                        string bundled = Path.Combine(folder, @"Lib\site-packages\imageio_ffmpeg\binaries");
                        if (!Directory.Exists(bundled))
                            continue;
                        string candidate = Directory.GetFiles(bundled, "ffmpeg-win-x86_64*.exe").OrderByDescending(path => path, Paths)
                            .FirstOrDefault();
                        if (candidate != null)
                            return candidate;
                    }
                }
                return null;
            }
        }

        private static Sample ReadVorbis(string path)
        {
            int channels = 0;
            int rate = 0;
            uint serial = 0;
            long frames = 0;
            bool ended = false;
            using (var input = File.OpenRead(path))
            {
                byte[] page = new byte[27];
                byte[] sizes = new byte[255];
                byte[] identity = new byte[30];
                while (input.Position < input.Length)
                {
                    if (ended || !TryRead(input, page, page.Length) ||
                        page[0] != 'O' || page[1] != 'g' || page[2] != 'g' || page[3] != 'S' || page[4] != 0)
                        return null;
                    int segmentCount = page[26];
                    if (!TryRead(input, sizes, segmentCount))
                        return null;
                    int payload = 0;
                    for (int i = 0; i < segmentCount; ++i)
                        payload += sizes[i];
                    long end = input.Position + payload;
                    if (end > input.Length)
                        return null;
                    uint pageSerial = BitConverter.ToUInt32(page, 14);
                    if (rate == 0)
                    {
                        if ((page[5] & 2) == 0 || segmentCount == 0 || sizes[0] != identity.Length ||
                            !TryRead(input, identity, identity.Length) || identity[0] != 1 ||
                            Encoding.ASCII.GetString(identity, 1, 6) != "vorbis" || BitConverter.ToUInt32(identity, 7) != 0)
                            return null;
                        serial = pageSerial;
                        channels = identity[11];
                        rate = BitConverter.ToInt32(identity, 12);
                        if ((channels != 1 && channels != 2) || rate <= 0)
                            return null;
                    }
                    else if (pageSerial != serial || (page[5] & 2) != 0)
                        return null;
                    long position = BitConverter.ToInt64(page, 6);
                    if (position >= 0)
                        frames = position;
                    ended = (page[5] & 4) != 0;
                    input.Position = end;
                }
                if (!ended || frames <= 0 || frames > int.MaxValue || input.Length > int.MaxValue)
                    return null;
                return new Sample { File = path, Rate = rate, Channels = channels, Frames = (int)frames, Bytes = input.Length };
            }
        }

        private static void AssignSamples(Overlay overlay, Pack pack)
        {
            int index = pack.NextIndex;
            foreach (var sample in overlay.Samples)
                sample.BankIndex = checked(index++);
        }

        private static void BuildDesign(Overlay overlay, SoundTables stock)
        {
            foreach (var sound in overlay.Sounds)
            {
                Definition definition = sound.Definition;
                string category = Field(definition.Fields, "category", "General");
                string eventPath;
                Clip only = sound.Clips.Count == 1 ? sound.Clips[0] : null;
                if (only != null && only.Event != null && only.Volume == 1 && only.Pitch == 1 &&
                    only.MinDistance == only.Event.MinDistance && only.MaxDistance == only.Event.MaxDistance &&
                    Flag(definition.Fields, "is3D", only.Event.Spatial) == only.Event.Spatial)
                    eventPath = only.Event.Path;
                else
                    eventPath = EmitEvent(overlay, sound, stock, category);
                if (category.IndexOfAny(new[] { '\t', '\r', '\n' }) >= 0)
                    category = "General";
                overlay.Registry.Append("sound ").Append(definition.Name).Append(' ').Append(category).Append('\n');
                overlay.Registry.Append("  clip event=").Append(eventPath.Substring("event:/".Length)).Append('\n');
            }
        }

        private static string EmitEvent(Overlay overlay, PreparedSound sound, SoundTables stock, string category)
        {
            int track = checked(stock.NextTrack++);
            int id = checked(stock.NextEvent++);
            int root = checked(stock.NextInstrument++);
            string path = "event:/WorkshopBridge/Sound/" + id.ToString(Culture);
            bool spatial = Flag(sound.Definition.Fields, "is3D", sound.Clips.Any(clip => clip.Sample != null || clip.Event.Spatial));
            bool sampleLoop = Flag(sound.Definition.Fields, "loop", false);
            bool loop = sound.Clips.Any(clip => clip.Sample != null ? sampleLoop : !clip.Event.OneShot);
            overlay.Design.AppendFormat(Culture, "track {0} 0 -1 1\n", track);
            if (sound.Clips.Count == 1)
                WriteClip(overlay.Design, root, track, sound.Clips[0], sampleLoop);
            else
            {
                int first = stock.NextInstrument;
                stock.NextInstrument = checked(first + sound.Clips.Count);
                overlay.Design.AppendFormat(Culture, "inst {0} 0 0 100 0 {1} 0 | multi 2 {2}", root, track, sound.Clips.Count);
                for (int i = 0; i < sound.Clips.Count; ++i)
                    overlay.Design.AppendFormat(Culture, " {0} {1}", first + i, Number(100.0 / sound.Clips.Count));
                overlay.Design.Append('\n');
                for (int i = 0; i < sound.Clips.Count; ++i)
                    WriteClip(overlay.Design, first + i, -1, sound.Clips[i], sampleLoop);
            }
            double minimum = sound.Clips.Min(clip => clip.MinDistance);
            double maximum = sound.Clips.Max(clip => clip.MaxDistance);
            long frames = loop ? 0 : sound.Clips.Max(clip => clip.Frames);
            overlay.Design.AppendFormat(Culture, "event {0} {1} {2} {3} {4} {5} {6} 0 0 {7}\n  params \n",
                id, path, spatial ? 1 : 0, loop ? 0 : 1, Number(minimum), Number(maximum), frames, track);
            if (frames > 0)
                overlay.Design.AppendFormat(Culture, "  own \n  place {0} 0 {1}\n", root, frames);
            else
                overlay.Design.AppendFormat(Culture, "  own {0}\n", root);
            int bus;
            string master = Field(sound.Definition.Fields, "master");
            string busName = Paths.Equals(master, "Music") ? "bus:/Music" :
                Paths.Equals(master, "Ambient") ? "bus:/InGame/Ambiance" :
                Paths.Equals(category, "UI") ? "bus:/Game/UI" : "bus:/InGame/Sfx";
            if (stock.Buses.TryGetValue(busName, out bus))
                overlay.Mixer.AppendFormat(Culture, "event {0} {1}\n", path, bus);
            return path;
        }

        private static void WriteClip(StringBuilder design, int id, int track, Clip clip, bool loop)
        {
            double gain = clip.Volume == 0 ? -200 : 20 * Math.Log10(clip.Volume);
            double pitch = 12 * Math.Log(clip.Pitch, 2);
            design.AppendFormat(Culture, "inst {0} {1} {2} 100 {3} {4} 0 | {5}\n",
                id, Number(gain), Number(pitch), loop && clip.Sample != null ? 1 : 0, track, clip.Instrument);
        }

        private static Pack ReadPack(string path)
        {
            using (var input = File.OpenRead(path))
            {
                if (ReadCount(input, 6) != 55799 || ReadCount(input, 5) != 5)
                    throw new InvalidDataException("The fork sound pack is not a supported PZDF envelope.");
                var keys = new HashSet<string>(StringComparer.Ordinal);
                long clipBytes = -1;
                long indexBytes = -1;
                for (int i = 0; i < 5; ++i)
                {
                    string key = ReadText(input);
                    if (!keys.Add(key))
                        throw new InvalidDataException("The fork sound pack header repeats a key.");
                    switch (key)
                    {
                        case "pzd":
                            if (ReadText(input) != "PZDF")
                                throw new InvalidDataException("The fork sound pack has an unexpected magic.");
                            break;
                        case "kind":
                            if (ReadText(input) != "SPAK")
                                throw new InvalidDataException("The fork sound pack has an unexpected kind.");
                            break;
                        case "version":
                            if (ReadCount(input, 0) != 1)
                                throw new InvalidDataException("The fork sound pack version is unsupported.");
                            break;
                        case "stamp":
                            if (ReadCount(input, 2) != 8 || input.Seek(8, SeekOrigin.Current) > input.Length)
                                throw new InvalidDataException("The fork sound pack has an invalid stamp.");
                            break;
                        case "sections":
                            if (ReadCount(input, 4) != 2)
                                throw new InvalidDataException("The fork sound pack audio sections are unsupported.");
                            clipBytes = ReadSection(input, "clips");
                            indexBytes = ReadSection(input, "index");
                            break;
                        default: throw new InvalidDataException("The fork sound pack header is unsupported.");
                    }
                }
                if (clipBytes < 0 || indexBytes < 0 || ReadCount(input, 2) != clipBytes || clipBytes > input.Length - input.Position)
                    throw new InvalidDataException("The fork sound pack has an incomplete audio section.");
                long clipOffset = input.Position;
                input.Seek(clipBytes, SeekOrigin.Current);
                if (ReadCount(input, 3) != indexBytes || indexBytes != input.Length - input.Position || indexBytes > int.MaxValue)
                    throw new InvalidDataException("The fork sound pack has an invalid sample index.");
                byte[] index = new byte[(int)indexBytes];
                if (!TryRead(input, index, index.Length))
                    throw new EndOfStreamException("The fork sound pack sample index was truncated.");
                int next = 0;
                foreach (string line in Lines(index))
                {
                    if (line.Length == 0 || line.StartsWith("#", StringComparison.Ordinal))
                        continue;
                    string[] words = Words(line);
                    int id;
                    if (words.Length < 7 || !int.TryParse(words[0], NumberStyles.None, Culture, out id))
                        throw new InvalidDataException("The fork sound pack sample index is invalid.");
                    next = Math.Max(next, checked(id + 1));
                }
                return new Pack { ClipsOffset = clipOffset, ClipsBytes = clipBytes, IndexText = Utf8.GetString(index), NextIndex = next };
            }
        }

        private static long ReadSection(Stream input, string expected)
        {
            if (ReadCount(input, 5) != 2)
                throw new InvalidDataException("The fork sound pack section header is invalid.");
            long size = -1;
            string name = null;
            for (int i = 0; i < 2; ++i)
            {
                switch (ReadText(input))
                {
                    case "len": size = ReadCount(input, 0); break;
                    case "name": name = ReadText(input); break;
                    default: throw new InvalidDataException("The fork sound pack section header is unsupported.");
                }
            }
            if (name != expected || size < 0)
                throw new InvalidDataException("The fork sound pack section order is unsupported.");
            return size;
        }

        private static int ReadByte(Stream input)
        {
            int value = input.ReadByte();
            if (value < 0)
                throw new EndOfStreamException("The fork sound pack header was truncated.");
            return value;
        }

        private static long ReadCount(Stream input, int kind)
        {
            int first = ReadByte(input);
            int extra = first & 31;
            if (first >> 5 != kind || extra >= 28)
                throw new InvalidDataException("The fork sound pack CBOR field is unsupported.");
            if (extra < 24)
                return extra;
            int count = 1 << (extra - 24);
            ulong result = 0;
            for (int i = 0; i < count; ++i)
                result = (result << 8) | (uint)ReadByte(input);
            if (result > (ulong)long.MaxValue)
                throw new InvalidDataException("The fork sound pack CBOR field is too large.");
            return (long)result;
        }

        private static string ReadText(Stream input)
        {
            long length = ReadCount(input, 3);
            if (length > 32)
                throw new InvalidDataException("The fork sound pack header contains an unexpected text field.");
            byte[] bytes = new byte[(int)length];
            if (!TryRead(input, bytes, bytes.Length))
                throw new EndOfStreamException("The fork sound pack header text was truncated.");
            return Utf8.GetString(bytes);
        }

        private static bool TryRead(Stream input, byte[] buffer, int length)
        {
            int offset = 0;
            while (offset < length)
            {
                int received = input.Read(buffer, offset, length - offset);
                if (received == 0)
                    return false;
                offset += received;
            }
            return true;
        }

        private static void WriteCount(Stream output, int kind, long value)
        {
            if (value < 24)
            {
                output.WriteByte((byte)((kind << 5) | (int)value));
                return;
            }
            int length = value <= byte.MaxValue ? 1 : value <= ushort.MaxValue ? 2 : value <= uint.MaxValue ? 4 : 8;
            int format = length == 1 ? 24 : length == 2 ? 25 : length == 4 ? 26 : 27;
            output.WriteByte((byte)((kind << 5) | format));
            for (int shift = (length - 1) * 8; shift >= 0; shift -= 8)
                output.WriteByte((byte)(value >> shift));
        }

        private static void WriteCborText(Stream output, string value)
        {
            byte[] text = Utf8.GetBytes(value);
            WriteCount(output, 3, text.Length);
            output.Write(text, 0, text.Length);
        }

        private static void WriteSection(Stream output, string name, long bytes)
        {
            WriteCount(output, 5, 2);
            WriteCborText(output, "len");
            WriteCount(output, 0, bytes);
            WriteCborText(output, "name");
            WriteCborText(output, name);
        }

        private static void WritePack(string original, string destination, Pack pack, List<Sample> samples, string key)
        {
            long totalBytes = pack.ClipsBytes;
            var index = new StringBuilder(pack.IndexText);
            if (index.Length > 0 && index[index.Length - 1] != '\n')
                index.Append('\n');
            foreach (var clip in samples)
            {
                index.AppendFormat(Culture, "{0} WorkshopBridge_{0} {1} {2} {3} {4} {5}\n", clip.BankIndex,
                    totalBytes, clip.Bytes, clip.Rate, clip.Channels, clip.Frames);
                totalBytes = checked(totalBytes + clip.Bytes);
            }
            byte[] indexBytes = Utf8.GetBytes(index.ToString());
            byte[] buffer = new byte[64 * 1024];
            using (var output = File.Create(destination))
            {
                WriteCount(output, 6, 55799);
                WriteCount(output, 5, 5);
                WriteCborText(output, "pzd");
                WriteCborText(output, "PZDF");
                WriteCborText(output, "kind");
                WriteCborText(output, "SPAK");
                WriteCborText(output, "stamp");
                WriteCount(output, 2, 8);
                for (int i = 0; i < 8; ++i)
                    output.WriteByte(byte.Parse(key.Substring(6 + i * 2, 2), NumberStyles.HexNumber, Culture));
                WriteCborText(output, "version");
                WriteCount(output, 0, 1);
                WriteCborText(output, "sections");
                WriteCount(output, 4, 2);
                WriteSection(output, "clips", totalBytes);
                WriteSection(output, "index", indexBytes.Length);
                WriteCount(output, 2, totalBytes);
                using (var stock = File.OpenRead(original))
                {
                    stock.Position = pack.ClipsOffset;
                    if (!Transfer(stock, pack.ClipsBytes, buffer, output).SequenceEqual(pack.Digest))
                        throw new IOException("The fork sound pack changed before the overlay was published.");
                }
                foreach (var clip in samples)
                {
                    using (var input = File.OpenRead(clip.File))
                    {
                        if (input.Length != clip.Bytes || !Transfer(input, clip.Bytes, buffer, output).SequenceEqual(clip.Digest))
                            throw new IOException("A Workshop sound changed before the overlay was published.");
                    }
                }
                WriteCount(output, 3, indexBytes.Length);
                output.Write(indexBytes, 0, indexBytes.Length);
            }
        }

        private static byte[] Transfer(Stream input, long count, byte[] buffer, Stream output = null)
        {
            using (var sha = SHA256.Create())
            {
                while (count > 0)
                {
                    int next = (int)Math.Min(count, buffer.Length);
                    if (!TryRead(input, buffer, next))
                        throw new EndOfStreamException("A sound input changed during conversion.");
                    if (output != null)
                        output.Write(buffer, 0, next);
                    sha.TransformBlock(buffer, 0, next, buffer, 0);
                    count -= next;
                }
                sha.TransformFinalBlock(buffer, 0, 0);
                return sha.Hash;
            }
        }

        private static string Fingerprint(SoundTables stock, Overlay overlay, Pack pack)
        {
            using (var sha = SHA256.Create())
            using (var stream = new CryptoStream(Stream.Null, sha, CryptoStreamMode.Write))
            using (var writer = new BinaryWriter(stream, Utf8, true))
            {
                writer.Write("PZRE-sound-overlay-1");
                foreach (var stockText in new[] { stock.Registry, stock.Design, stock.Mixer })
                {
                    writer.Write(stockText.Length);
                    writer.Write(stockText);
                }
                writer.Write(overlay.Registry.ToString());
                writer.Write(overlay.Design.ToString());
                writer.Write(overlay.Mixer.ToString());
                if (pack != null)
                {
                    byte[] buffer = new byte[64 * 1024];
                    using (var input = File.OpenRead(stock.Pack))
                    {
                        input.Position = pack.ClipsOffset;
                        pack.Digest = Transfer(input, pack.ClipsBytes, buffer);
                    }
                    writer.Write(pack.IndexText);
                    writer.Write(pack.Digest);
                    foreach (var clip in overlay.Samples)
                    {
                        using (var input = File.OpenRead(clip.File))
                        {
                            if (input.Length != clip.Bytes)
                                throw new IOException("A Workshop sound changed during conversion.");
                            clip.Digest = Transfer(input, clip.Bytes, buffer);
                        }
                        writer.Write(clip.Rate);
                        writer.Write(clip.Channels);
                        writer.Write(clip.Frames);
                        writer.Write(clip.Digest);
                    }
                }
                writer.Flush();
                stream.FlushFinalBlock();
                return "sound-" + Hex(sha.Hash);
            }
        }

        private static string Hex(byte[] digest)
        {
            return BitConverter.ToString(digest).Replace("-", "").ToLowerInvariant();
        }

        private static string[] Files(Overlay overlay)
        {
            var files = new List<string> { RegistryFile };
            if (overlay.Design.Length != 0) files.Add(DesignFile);
            if (overlay.Mixer.Length != 0) files.Add(MixerFile);
            if (overlay.Samples.Count != 0) files.Add(PackFile);
            return files.ToArray();
        }

        private static void WriteOverlay(byte[] original, string path, StringBuilder additions, bool first)
        {
            byte[] bytes = Utf8.GetBytes(additions.ToString());
            using (var output = File.Create(path))
            {
                if (first)
                    output.Write(bytes, 0, bytes.Length);
                output.Write(original, 0, original.Length);
                if (!first)
                {
                    output.WriteByte((byte)'\n');
                    output.Write(bytes, 0, bytes.Length);
                }
            }
        }

        private static string[] Words(string line)
        {
            return line.Split((char[])null, StringSplitOptions.RemoveEmptyEntries);
        }

        private static string Status(Overlay overlay, int definitions)
        {
            return string.Format(Culture,
                "Prepared {0} of {1} sound declarations using {2} loose clips, including {8} conversions. " +
                "{3} declarations have partial clip coverage. Unavailable FMOD events {4}, missing audio files {5}, " +
                "unsupported audio files {6}, empty declarations {7}.",
                overlay.Sounds.Count, definitions, overlay.Samples.Count, overlay.Partial, overlay.MissingEvents,
                overlay.MissingFiles, overlay.UnsupportedAudio, overlay.Empty, overlay.Converted);
        }
    }
}
