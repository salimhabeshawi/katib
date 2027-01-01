"""Run the same keys in Neovim and in Katib and list every difference.

Usage: vim_compare.py PATH/TO/vimreplay [-v] [-k "KEYS ..."] [--random N [SEED]] [--save]

--save writes tests/vim_cases.json, one case per command with Neovim's result, which
the test suite checks where there is no Neovim.
"""
import collections, json, os, random, subprocess, sys, tempfile
from pathlib import Path

P = "one two three\nfour, five-six  seven.\n\n  indented (a b) line\nx = foo(bar, baz) + 12;\nlast line here"
D = "First one. Second one!  Third is here?\nIt goes on. Then ends.\n\nNew para one.\nMore of it.\n\n\nTail."
Q = "say \"hello there\" and 'bye' now\nf(a, [1, 2], {k: v})\n<p>text <b>bold</b> end</p>\n{\n  inner\n  two\n}\nend"
A = "كتاب جديد، هنا سطر\nالسَّلَامُ عَلَيْكُم\nسطر ثالث (قوس) نص\nEnglish و عربي"
N = "a 7 b 10\nx-5 y -3 z\n0x0f 007\n1\n1\n1"
L = "- one\n- two\n- three\n- four\n- five"

MOTIONS = "h l j k w b e W B E ge gE 0 ^ $ g_ G gg { } ( ) % + - _ | 5| fe Fo te To fi; fi;; fi, ti; 3w 2b 2e 3l 2j 2k 3G 2gg 50% * # /li<CR> ?o<CR> /li<CR>n /li<CR>N /e/e<CR> /e/+1<CR> [( ]) <Space> <BS> <CR>".split()
OPS = [o + m for o in ("d", "c", "y", ">", "gU") for m in
       "w b e W E ge 0 ^ $ G gg j k { } ( ) % fe te Fo To 2w 3e 2j iw aw iW aW ip ap is as i( a( i\" a\" h l _ + - /li<CR> vj Vw ve <Space> <BS>".split()]
OPS = [o + ("X<Esc>" if o[0] == "c" else "") for o in OPS]
LINES = """dd 2dd 5dd cc yy yyp yyP 3yyp ddp ddP ddkP xp X 3x 3X D C1<Esc> S1<Esc> s1<Esc> 3s1<Esc> Y$p J 2J 3J gJ 3gJ ~ 5~ rx 3rx r<CR> 9rx
i1<Esc> a1<Esc> I1<Esc> A1<Esc> o1<Esc> O1<Esc> 3i1<Esc> 3A12<Esc> 2o1<Esc> 2O1<Esc> gI1<Esc> i1<CR>2<Esc> i1<BS><BS>2<Esc> Rabc<Esc> 3Rab<Esc> Rabc<BS><BS><Esc> i1<C-w>2<Esc> A␣x␣y<C-w>z<Esc> A␣x<C-u>z<Esc> A1<C-o>02<Esc>
o<Esc> jjo<Esc> jjjo<Esc> jjjo1<CR>2<Esc> jjjS<Esc> jjjA<CR><Esc> >>  << 2>> >>. g~~ guu gUU g?? gUgU g~iw guiw g?w gUiw~
ylvp yiwP yiwwviwp yiwjviwP yiwVp yyviwp yyVjp yyjVp dwP dwp dw. dwu dwwu dwuu ddu ddjdduu ddu<C-r> xxxuu<C-r> x. 2x. 2x3. dd. A1<Esc>j. A1<Esc>u ciwx<Esc>w. ciwx<Esc>u I-<Esc>j.j. ox<Esc>. cwab<Esc>u. dwj.u
"ayiw"byyj"ap"bp "ayw"Ayyj"ap "add"ap dwdd"-p dddd"2p dddd"1p.. "_ddp yydd"0p yiwdiw"0P dw"-P
qaxq@a qaxjq2@a qaA1<Esc>jq@a@@ qaA!<Esc>j0q3@a qaf,xq@ax qqdwq@q. 2qqx
mawd`a majd'a maj`a mawwd`a mxgg'x ma5x`ap jmaggd'a '[ yiw`] 2yyj`[ ddjmak''  G`` /li<CR>`` Gx`. Gx'. Gxgg`.
p P 3p yyGp yyjgp yyjgP yiwgP yw3p "ayyG2"ap ddGp""".split()
VISUAL = """vd vld v3ly$p v$d v$y$p vjd vjy$p vkd vwd ved viwd vawd vipd vapd visd vasd vi(d va(d vi"d vit viwiwd viwawd vipipd vGd vggd v}d
vlc1<Esc> vjc1<Esc> vlU vju v$~ vg?  vjJ vjgJ VJ Vd Vjd Vjy$p Vkd Vc1<Esc> VjU V> V> Vj> Vj2> Vj< v>  vlr- vjr- Vr- v$r- vld. vjd. Vjd. vlc1<Esc>w.
vlox voh<Esc>x vjo<Esc>x v<Esc>gvd vjl<Esc>gvd Vj<Esc>jgvd vj<Esc>`<x vj<Esc>`>x vwp yiwwvep yywVp vlyP vwI1<Esc> vjI1<Esc> vwA1<Esc> VI1<Esc> VA1<Esc> VjA1<Esc> vX vjX vD vY$p vS1<Esc> vR1<Esc>
<C-v>jd <C-v>jld <C-v>j$d <C-v>jjlly$p <C-v>jy$p <C-v>jyP <C-v>jlyGp <C-v>jlc1<Esc> <C-v>jjI1<Esc> <C-v>jjlA1<Esc> <C-v>jj$A1<Esc> <C-v>jjI1<Esc>u <C-v>jlr- <C-v>jl~ <C-v>jlU <C-v>jlD <C-v>jlC1<Esc> <C-v>jlox <C-v>jlOd <C-v>kd <C-v>jlJ <C-v>jl> <C-v>jlld. <C-v>jjo<Esc>x <C-v>j$y$p <C-v>jlywP
v/li<CR>d vfed vted v2wd v2iwd viwy$p vawy$p ggVGd ggVGy$p v% v%d v*<Esc>x""".split()
EX = """:2<CR> :$<CR> :d<CR> :2d<CR> :2,3d<CR> :%d<CR> :.,+1d<CR> :.,$d<CR> :1d<CR>p :s/o/0/<CR> :s/o/0/g<CR> :%s/o/0/g<CR> :%s/o/0/<CR> :%s/e$/E/<CR> :%s/^/>␣/<CR> :%s/\\<./\\u&/g<CR> :%s/\\(\\w\\+\\)␣\\(\\w\\+\\)/\\2␣\\1/<CR> :%s/o\\|e/_/g<CR> :%s/\\s\\+/␣/g<CR> :%s/i\\n//<CR> :%s/␣/\\r/<CR> :%s/\\v(\\w+)␣(\\w+)/\\2-\\1/g<CR> :%s/x*/-/g<CR> :s/o/0/<CR>j& :s/o/0/<CR>:%&&<CR> :s/o/0/<CR>u :%s/l\\zsi/I/g<CR> :%s/[aeiou]/\\U&/g<CR> :%s/\\w\\{4}/<&>/g<CR> :%s/.\\{-}e/#/<CR> :2,3s/e/E/g<CR> :%s/e/E/g|2d<CR> :%s/zzz/a/e<CR>x :%s#o#/#g<CR> :%s/\\Cn/N/g<CR> :%s/\\cL/_/g<CR>
:2t.<CR> :2t0<CR> :t$<CR> :1,2t3<CR> :m$<CR> :2m0<CR> :1m2<CR> :2,3m0<CR> :3m1<CR> :m+1<CR> :j<CR> :1,3j<CR> :j!<CR> :2,3j<CR> :><CR> :2,3><CR> :2,3>><CR> :<<CR> :g/o/d<CR> :v/o/d<CR> :g/e/s/e/E/<CR> :g/o/m0<CR> :g/o/t.<CR> :g/o/norm␣A!<CR> :g/o/norm␣x<CR> :g!/o/d<CR> :g/o/j<CR> :%norm␣A;<CR> :2,3norm␣I-<CR> :norm␣dw<CR> :norm␣Ax<CR>u
:y<CR>p :2y<CR>P :2,3y␣a<CR>"ap :2d␣a<CR>"aP :pu<CR> yy:pu<CR> yy:2pu<CR> yy:pu!<CR> :sort<CR> :sort!<CR> :sort␣n<CR> :sort␣u<CR> :2ka<CR>'ax majj:'a,.d<CR> Vj:d<CR> Vj:s/e/E/g<CR> Vj:norm␣A.<CR> :/five/d<CR> :?o?d<CR> :/li/+1d<CR> :u<CR>x x:u<CR> xx:u<CR>:red<CR> :nmap␣Q␣dw<CR>Q :s/o/0/<CR>:s/e/E/<CR>u :%s/o/0/g<CR>u :%s/o/0/g<CR>uu :g/o/d<CR>u""".split()
NUM = "<C-a> <C-x> 5<C-a> 20<C-x> $<C-a> w<C-a> jw<C-a> j$<C-x> jj<C-a> jjw<C-a> jjjVG<C-a> jjjVGg<C-a> jjjVG3g<C-x> <C-a>. <C-a>u VG<C-a> jjj<C-v>GI0<Esc>".split()
LINES = [k.replace('␣', ' ') for k in LINES]
EX = [k.replace('␣', ' ') for k in EX]
OBJ = [o + a + k + ("X<Esc>" if o == "c" else "") for o in "dcy" for a in "ia" for k in "\"'`()b[]{}Bt<>wsp"] + ["d2ap", "d2aw", "d3iw", "c2iwX<Esc>", "d2i(", "d2a{", "vi(i(d", "va(a(d", "vititd", "vatatd", "vi\"d", "va\"d", "v2i(d", "yi(P", "yi{p", "d2as", "d2is", "vapapd", "vawawd", "vasasd"]

def positions(text):
    rows = text.split("\n")
    return [(l, c) for l, r in enumerate(rows) for c in sorted({0, len(r) // 3, len(r) // 2, max(0, len(r) - 1)}) if c == 0 or (c < len(r) and r[c] not in "\u064b\u064c\u064d\u064e\u064f\u0650\u0651\u0652")]

def corpus():
    for text, keys in ((P, MOTIONS + OPS + LINES + VISUAL + EX), (D, MOTIONS + OBJ + [k for k in OPS if "(" in k or ")" in k or "}" in k or "{" in k]),
                       (Q, OBJ + ["%", "d%", "[{", "]}", "[(", "])"]), (A, MOTIONS + OPS + [k for k in LINES if "f," not in k] + VISUAL), (N, NUM), (L, EX + ["dd", "ddp", "ddGp"])):
        for line, col in positions(text):
            for k in keys:
                yield dict(text=text, line=line, col=col, keys=k)

def randoms(n, seed):
    r = random.Random(seed)
    pool = [k for k in MOTIONS + OPS + LINES + VISUAL + NUM + OBJ if not k.startswith(("/", "?"))]
    for _ in range(n):
        text = r.choice([P, D, Q, L, N])
        line, col = r.choice(positions(text))
        yield dict(text=text, line=line, col=col, keys="".join(r.choice(pool) + "<Esc>" for _ in range(r.randint(2, 5))))

args = sys.argv[1:]
verbose = "-v" in args
only = args[args.index("-k") + 1].split() if "-k" in args else None
if "--random" in args:
    i = args.index("--random")
    cases = list(randoms(int(args[i + 1]), int(args[i + 2]) if len(args) > i + 2 and args[i + 2].isdigit() else 1))
else:
    cases = [c for c in corpus() if not only or c["keys"] in only]

crashed, broken = [], []
def no_core():
    import resource
    resource.setrlimit(resource.RLIMIT_CORE, (0, 0))

def run(command, part, env, crashes):
    """One result per case. A case that ends the program is noted, and the next one starts a new one."""
    done = []
    while len(done) < len(part):
        with tempfile.NamedTemporaryFile("w", suffix=".json") as f:
            json.dump(part[len(done):], f); f.flush()
            try:
                r = subprocess.run([f.name if a == "CASES" else a for a in command], capture_output=True, preexec_fn=no_core, timeout=40, env={**os.environ, **env, "CASES": f.name})
                out, why = r.stdout, r.stderr[-250:].decode(errors="replace").strip()
            except subprocess.TimeoutExpired as e:
                out, why = e.stdout or b"", "does not end"
        done += [json.loads(x) for x in out.decode(errors="replace").splitlines() if x.endswith("}")]
        if len(done) < len(part):
            c = part[len(done)]
            crashes.append((c["keys"], c["line"], c["col"], c["text"], why))
            done.append(None)
    return done

def both(part):
    byte = [{**c, "col": len(c["text"].split("\n")[c["line"]][:c["col"]].encode())} for c in part] # as Neovim counts
    lua = str(Path(__file__).with_suffix(".lua"))
    return list(zip(part, run(["nvim", "--headless", "-u", "NONE", "-i", "NONE", "-l", lua], byte, {}, crashed),
                    run([args[0], "CASES"], part, {"QT_QPA_PLATFORM": "offscreen"}, broken)))

from concurrent.futures import ThreadPoolExecutor
size = max(1, len(cases) // 16 + 1)
with ThreadPoolExecutor(8) as pool:
    results = [x for part in pool.map(both, [cases[i:i + size] for i in range(0, len(cases), size)]) for x in part]
bad = collections.OrderedDict()
for c, v, k in results:
    if v is None or k is None:
        continue
    diff = [f for f in ("text", "line", "col") if v[f] != k[f]] + (["reg"] if v["reg"].rstrip("\n") != k["reg"].rstrip("\n") else [])
    if diff:
        bad.setdefault(c["keys"], []).append((c, v, k, diff))
for b in broken:
    print("KATIB CRASHED:", *map(repr, b))
if crashed:
    print(f"Neovim itself crashed on {len(crashed)}: {sorted({c[0] for c in crashed})[:8]}")
if "--save" in args:
    kept = {}
    for n, (c, v, k) in enumerate(results):
        if v and k and all(v[f] == k[f] for f in ("text", "line", "col")) and "\ufffd" not in v["text"]:
            kept.setdefault((c["keys"], c["text"]), []).append({**c, "result": v["text"], "toLine": v["line"], "toCol": v["col"]})
    texts = [P, D, Q, A, N, L]
    rows = []
    for (keys, text), found in kept.items():
        c = found[len(keys) * 7 % len(found)]
        rows.append([texts.index(text), c["line"], c["col"], keys, None if c["result"] == text else c["result"], c["toLine"], c["toCol"]])
    line = lambda x: json.dumps(x, ensure_ascii=False)
    Path(__file__).with_name("vim_cases.json").write_text('{"texts":\n' + line(texts) + ',\n"cases": [\n' + ",\n".join(map(line, rows)) + "\n]}\n")
print(f"{len(cases)} cases, {sum(map(len, bad.values()))} differ, in {len(bad)} of {len({c['keys'] for c in cases})} commands")
for keys, items in sorted(bad.items(), key=lambda b: -len(b[1])):
    c, v, k, diff = min(items, key=lambda i: (not i[0]["text"].isascii(), len(i[0]["text"])))
    print(f"\n{keys}  ({len(items)}x, {'+'.join(diff)}) at {c['line']}:{c['col']} of {(c['text'] + chr(10)).splitlines()[c['line']]!r}")
    if verbose:
        for name, r in (("vim  ", v), ("katib", k)):
            print(f"   {name} {r['line']}:{r['col']} reg={r['reg'][:40]!r}" + (f" {r['text']!r}" if "text" in diff else ""))
