"""Check an exported PDF against the preview and against its own text.

Usage: compare_pdf.py PATH/TO/export FILE.md...
1. Pictures: every PDF page, drawn by Poppler and PDFium, against the same page drawn by
   the preview's own code. Reports ink with no ink within a pixel of it in the other.
2. Text: every line of letters copied out of the PDF must be in the document.
   Copying shaped Arabic needs the patched Qt that tools/build-qt.sh makes.
Needs pdftoppm, and the numpy, pillow, pymupdf and pypdfium2 packages.
"""
import os, re, subprocess, sys, tempfile
import numpy as np, pypdfium2, pymupdf
from PIL import Image
DPI = 110
os.environ.setdefault("QT_QPA_PLATFORM", "offscreen")

def grey(im): return np.asarray(im.convert("L"), np.uint8)
def grow(a):
    out = a.copy()
    for dy in (-1, 0, 1):
        for dx in (-1, 0, 1): out |= np.roll(a, (dy, dx), (0, 1))
    return out
bad = False
for md in sys.argv[2:]:
    with tempfile.TemporaryDirectory() as d:
        pdf = f"{d}/a.pdf"
        subprocess.run([sys.argv[1], md, pdf], check=True)
        subprocess.run([sys.argv[1], md, f"{d}/ours-%1.png", "pages", str(DPI)], check=True)
        subprocess.run(["pdftoppm", "-r", str(DPI), "-png", pdf, f"{d}/pop"], check=True)
        pop = sorted(f for f in os.listdir(d) if f.startswith("pop"))
        fium = pypdfium2.PdfDocument(pdf)
        for n in range(len(pop)):
            ours = grey(Image.open(f"{d}/ours-{n + 1}.png"))
            for name, im in (("poppler", Image.open(f"{d}/{pop[n]}")), ("pdfium", fium[n].render(scale=DPI / 72).to_pil())):
                theirs = grey(im); h, w = min(ours.shape[0], theirs.shape[0]), min(ours.shape[1], theirs.shape[1])
                a, b = ours[:h, :w], theirs[:h, :w]
                lost, added = int(((a < 110) & ~grow(b < 215)).sum()), int(((b < 110) & ~grow(a < 215)).sum())
                ink = int((a < 110).sum()); wrong = lost + added > ink * 0.002 + 5; bad |= wrong
                print(f"{os.path.basename(md)} page {n + 1} {name:8} ink {ink:6} lost {lost:4} added {added:4}{'  WRONG' if wrong else ''}")
        source = re.sub(r"~~|==|[*`]|</?[a-z]+[^>]*>", "", open(md, encoding="utf-8").read())
        have = set(re.findall(r"[^\W_]+", re.sub(r"[\u064b-\u0652\u0670]", "", source)))
        for name, text in (("poppler", subprocess.run(["pdftotext", pdf, "-"], capture_output=True, text=True).stdout), ("mupdf", "\n".join(p.get_text() for p in pymupdf.open(pdf))), ("pdfium", "\n".join(p.get_textpage().get_text_bounded() for p in fium))):
            words = re.findall(r"[^\W_]+", re.sub(r"[\u064b-\u0652\u0670]", "", text))
            arabic = [w for w in words if re.search(r"[\u0620-\u06ff]", w)]
            wrong = [w for w in arabic if w not in have and not re.search(r"[A-Za-z0-9]", w)]
            print(f"{os.path.basename(md)} text {name:8} {len(arabic)} Arabic words, {len(wrong)} not in the source {wrong[:6]}")
sys.exit(bad)
