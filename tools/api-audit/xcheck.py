"""Check .X text meshes against the fork's pzrbak reader (a port of pzrbak_x.odin's x_tokens and x_mesh).

Usage: xcheck.py MAP.tsv   (lines: converted-file <tab> original-file)
Prints each file the reader would reject, with the reason, grouped by reason.
"""
import collections, re, sys

def tokens(text):
    out, i, n = [], 0, len(text)
    digit = lambda c: '0' <= c <= '9'
    alpha = lambda c: ('a' <= c <= 'z') or ('A' <= c <= 'Z') or c == '_'
    def exponent(i):
        if i < n and text[i] in 'eE':
            j = i + 1
            if j < n and text[j] in '+-': j += 1
            k = j
            while k < n and digit(text[k]): k += 1
            if k > j: return k
        return i
    while i < n:
        c = text[i]
        if c == '"':
            e = text.find('"', i + 1)
            if e >= 0:
                out.append(text[i:e + 1]); i = e + 1; continue
        if c in '{}':
            out.append(c); i += 1; continue
        j = i
        if j < n and text[j] in '+-': j += 1
        d = j
        while d < n and digit(text[d]): d += 1
        if d < n and text[d] == '.' and d + 1 < n and digit(text[d + 1]):
            f = d + 1
            while f < n and digit(text[f]): f += 1
            e = exponent(f); out.append(text[i:e]); i = e; continue
        if d > j:
            e = exponent(d); out.append(text[i:e]); i = e; continue
        if alpha(c):
            e = i + 1
            while e < n and (alpha(text[e]) or digit(text[e]) or text[e] in '-.'): e += 1
            out.append(text[i:e]); i = e; continue
        i += 1
    return out

class Bad(Exception): pass

def num(t):
    try: return float(t)
    except Exception: raise Bad(f'"{t}" is no number')

def int_of(t):
    if not re.fullmatch(r'[+-]?\d+', t): raise Bad(f'"{t}" is no count')
    return int(t)

def skip_block(toks, i):
    depth, j = 0, i
    while j < len(toks):
        t = toks[j]; j += 1
        if t == '{': depth += 1
        elif t == '}':
            depth -= 1
            if depth == 0: return j
    return j

def check(text):
    toks = tokens(text); n = len(toks); i = 0
    try:
        while i < n:
            t = toks[i]
            if t == 'template': i = skip_block(toks, i + 2); continue
            if t == 'Frame':
                i += 1
                if toks[i] != '{': i += 1
                i += 1; continue
            if t == 'FrameTransformMatrix':
                i += 2
                for k in range(16): num(toks[i + k])
                i += 17; continue
            if t != 'Mesh': i += 1; continue
            i += 1
            if toks[i] != '{': i += 1
            i += 1
            nv = int_of(toks[i]); i += 1
            for _ in range(nv):
                num(toks[i]); num(toks[i + 1]); num(toks[i + 2]); i += 3
            nf = int_of(toks[i]); i += 1
            for _ in range(nf):
                k = int_of(toks[i]); i += 1
                for j in range(k): int_of(toks[i + j])
                i += k
            while toks[i] != '}':
                w = toks[i]
                if w == 'MeshNormals':
                    i += 1
                    if toks[i] != '{': i += 1
                    i += 1
                    nn = int_of(toks[i]); i += 1
                    for _ in range(nn):
                        num(toks[i]); num(toks[i + 1]); num(toks[i + 2]); i += 3
                    nfn = int_of(toks[i]); i += 1
                    for _ in range(nfn):
                        k = int_of(toks[i]); i += 1
                        for j in range(k): int_of(toks[i + j])
                        i += k
                    i += 1
                elif w == 'MeshTextureCoords':
                    i += 1
                    if toks[i] != '{': i += 1
                    i += 1
                    nu = int_of(toks[i]); i += 1
                    for _ in range(nu):
                        num(toks[i]); num(toks[i + 1]); i += 2
                    i += 1
                elif w == 'SkinWeights':
                    i += 2; i += 1
                    k = int_of(toks[i]); i += 1
                    for j in range(k): int_of(toks[i + j])
                    i += k
                    for j in range(k): num(toks[i + j])
                    i += k
                    for j in range(16): num(toks[i + j])
                    i += 17
                elif w == '{': i = skip_block(toks, i)
                elif i + 1 < n and toks[i + 1] == '{': i = skip_block(toks, i + 1)
                elif i + 2 < n and toks[i + 2] == '{': i = skip_block(toks, i + 2)
                else: i += 1
            i += 1
    except Bad as e:
        return str(e)
    except IndexError:
        return "ends early"
    return None

if __name__ == '__main__':
    groups = collections.defaultdict(list)
    total = 0
    for line in open(sys.argv[1], encoding='utf-8'):
        conv, orig = line.rstrip('\n').split('\t')
        total += 1
        data = open(conv, 'rb').read().decode('latin-1')
        why = check(data)
        if why:
            binary = open(orig, 'rb').read(12)[8:12] == b'bin '
            groups[re.sub(r'"[^"]*"', '"X"', why) + (' [binary source]' if binary else ' [text source]')].append((orig, why))
    print(f'{total} meshes, {sum(len(v) for v in groups.values())} rejected')
    for k, v in sorted(groups.items(), key=lambda kv: -len(kv[1])):
        print(f'{len(v):5}  {k}')
        for orig, why in v[:4]: print('       ', why, orig)
