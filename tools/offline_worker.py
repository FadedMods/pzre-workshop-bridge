"""CPU-only translation companion. No network or persistent text history."""
import ctypes, html, mmap, os, re, sys, time
from functools import lru_cache
from pathlib import Path
import ctranslate2
import sentencepiece
from lingua import Language, LanguageDetectorBuilder

ROOT = Path(__file__).resolve().parent
CODES = dict(RU=Language.RUSSIAN, PL=Language.POLISH, CN=Language.CHINESE,
             ES=Language.SPANISH, DE=Language.GERMAN)
PROTECTED = re.compile(r'(<[^>\n]+>|\{[^{}\n]*\}|\[[^\]\n]*\]|https?://\S+|'
                       r'%[0-9.$+-]*[a-zA-Z]?|\b[\w]+(?:[._:][\w]+)+\b|'
                       r'[-+]?\d+(?:[.,]\d+)*%?|\r?\n|\t)')
NUMBER = re.compile(r'\d+(?:[.,]\d+)*')

class PolishBPE:
    def __init__(self, path):
        self.ranks = {tuple(line.split()): i for i, line in
                      enumerate(path.read_text(encoding="utf8").splitlines()[1:])}

    @lru_cache(maxsize=8192)
    def pieces(self, word):
        seq = list(word)
        seq[-1] += "</w>"
        while len(seq) > 1:
            pairs = list(zip(seq, seq[1:]))
            best = min(pairs, key=lambda p: self.ranks.get(p, 10**9))
            if best not in self.ranks:
                break
            merged = []
            i = 0
            while i < len(seq):
                if i < len(pairs) and pairs[i] == best:
                    merged.append(''.join(best))
                    i += 2
                else:
                    merged.append(seq[i])
                    i += 1
            seq = merged
        seq[-1] = seq[-1].removesuffix("</w>")
        return [x+"@@" for x in seq[:-1]] + [seq[-1]]

    def encode(self, text):
        return [part for word in re.findall(r"\w+|[^\w\s]", text)
                for part in self.pieces(word.replace("'", "&apos;"))]

    def decode(self, parts):
        text = html.unescape(" ".join(parts).replace("@@ ", ""))
        return re.sub(r" +([.,:;!?])", r"\1", text)

class Translator:
    def __init__(self, code):
        folder = ROOT/"models"/code
        self.engine = ctranslate2.Translator(str(folder/"model"), device="cpu",
                                            compute_type="int8", intra_threads=2)
        self.tokenizer = (PolishBPE(folder/"bpe.model") if code == "PL" else
                          sentencepiece.SentencePieceProcessor(model_file=str(folder/"sentencepiece.model")))
        self.detector = LanguageDetectorBuilder.from_languages(
            Language.ENGLISH, *CODES.values()).build()
        self.code = code

    @lru_cache(maxsize=4096)
    def phrase(self, source):
        if not re.search("[A-Za-z]{2}", source) or re.search(r"[^\x00-\x7f\u2010-\u2026]", source):
            return source
        if re.fullmatch(r"[A-Z0-9]{1,4}|[a-z]+(?:[A-Z]\w+)+", source):
            return source
        lang = self.detector.detect_language_of(source)
        # Short labels often tie with German. Accept a close English match.
        if lang not in (Language.ENGLISH, None) and not (len(source.split()) <= 4 and
                self.detector.compute_language_confidence(source, Language.ENGLISH) >= .32):
            return source
        tokens = (self.tokenizer.encode(source) if self.code == "PL" else
                  self.tokenizer.encode(source, out_type=str))
        if not tokens or len(tokens) > 256:
            return source
        result = self.engine.translate_batch([tokens], beam_size=2,
            max_decoding_length=min(512, 3*len(tokens)+12), disable_unk=True)[0]
        value = self.tokenizer.decode(result.hypotheses[0]).replace("▁", " ").strip()
        if self.code == "CN":
            value = re.sub(r" +([。！？，])", r"\1", value)
        if (not value or len(value) > 4*len(source)+30 or NUMBER.findall(source) != NUMBER.findall(value)
                or any(ch in value for ch in "\r\n\t\x00<>{}")):
            return source
        return value

    def translate(self, line):
        if not line or len(line) > 2048 or ":\\" in line:
            return line
        if NUMBER.search(line) and not re.search(r"[<>{}\[\]%_\n\t]|https?://", line):
            whole = self.phrase(line)
            if whole != line:
                return whole
        parts = PROTECTED.split(line)
        for i in range(0, len(parts), 2):
            part = parts[i]
            text = part.strip()
            if text:
                parts[i] = part.replace(text, self.phrase(text), 1)
        return "".join(parts)

def serve(code, pid, name):
    kernel = ctypes.WinDLL("kernel32", use_last_error=True)
    kernel.OpenProcess.restype = ctypes.c_void_p
    process = kernel.OpenProcess(0x100000, False, pid)
    if not process:
        return
    process = ctypes.c_void_p(process)
    with mmap.mmap(-1, 128*4096, tagname=name) as slots:
        translator = Translator(code)
        while kernel.WaitForSingleObject(process, 0) == 258:
            busy = False
            for offset in range(0, len(slots), 4096):
                if slots[offset] != 1:
                    continue
                busy = True
                raw = slots[offset+4:offset+4096].split(b"\0", 1)[0]
                try:
                    result = translator.translate(raw.decode()).encode()
                    if 0 < len(result) < 4092:
                        slots[offset+4:offset+5+len(result)] = result + b"\0"
                except Exception:
                    pass  # Return the original bytes on a bad token or model failure.
                slots[offset] = 2
                if kernel.WaitForSingleObject(process, 0) != 258:
                    return
            if not busy:
                time.sleep(.02)

if __name__ == "__main__":
    serve(sys.argv[1], int(sys.argv[2]), sys.argv[3])
