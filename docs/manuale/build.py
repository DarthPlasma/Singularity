#!/usr/bin/env python3
"""The manual as a PDF: manuale.md (a small Markdown: # chapters, ## sections,
paragraphs, - lists, | tables, > notes, ``` code, **bold**, *italic*, `code`,
![caption](figure)) with the pictures figure.sh made in raw/, made into
manuale.html and printed by Chrome, without a window, to
docs/Manuale-Singularity.pdf. {{functions}} and {{constants}} are the lists of
src/core/expr.cpp; the version is the one of CMakeLists.txt.

  python3 docs/manuale/build.py
"""
import html
import os
import re
import subprocess

from PIL import Image

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.join(HERE, "..", "..")
RAW = os.path.join(HERE, "raw")
IMG = os.path.join(HERE, "img")
with open(os.path.join(ROOT, "CMakeLists.txt"), encoding="utf-8") as f:
    VERSION = re.search(r"project\(singularity VERSION ([0-9.]+)", f.read()).group(1)
WORDS = {"figure": "Figura", "title": "Manuale di Singularity", "sub": "Manuale d'uso", "version": "Versione",
         "contents": "Indice", "lang": "it", "md": "manuale.md", "html": "manuale.html"}
CHROME = "/Applications/Google Chrome.app/Contents/MacOS/Google Chrome"


def picture(name):
    """raw/name.png as img/name.jpg, at most 1600 pixels wide."""
    src = os.path.join(RAW, FIGURES[name][0] + ".png")
    dst = os.path.join(IMG, name + ".jpg")
    if not os.path.exists(src):
        if not os.path.exists(dst):
            raise SystemExit("missing figure: " + name)
        return os.path.basename(IMG) + "/" + name + ".jpg"
    if not os.path.exists(dst) or os.path.getmtime(dst) < os.path.getmtime(src):
        im = Image.open(src).convert("RGBA")
        ground = Image.new("RGBA", im.size, "#ececec")  # the docks' titles are transparent
        im = Image.alpha_composite(ground, im).convert("RGB")
        if len(FIGURES[name]) > 1:
            x0, y0, x1, y1 = FIGURES[name][1]
            im = im.crop((round(x0 * im.width), round(y0 * im.height), round(x1 * im.width), round(y1 * im.height)))
        if im.width > 1600:
            im = im.resize((1600, round(im.height * 1600 / im.width)), Image.LANCZOS)
        im.save(dst, quality=84, optimize=True)
    return os.path.basename(IMG) + "/" + name + ".jpg"


def inline(text):
    text = html.escape(text, quote=False)
    text = re.sub(r"`([^`]+)`", r"<code>\1</code>", text)
    text = re.sub(r"\*\*([^*]+)\*\*", r"<b>\1</b>", text)
    text = re.sub(r"(?<![\w*])\*([^*]+)\*(?!\w)", r"<i>\1</i>", text)
    return text


def convert(lines):
    out, toc = [], []
    chapter = section = figure = 0
    para, items, rows = [], [], []

    def flush():
        nonlocal para, items, rows
        if para:
            out.append("<p>" + inline(" ".join(para)) + "</p>")
        if items:
            tag = "ol" if items[0][2] else "ul"
            out.append(f"<{tag}>")
            for depth, text, number in items:
                kind = " class='sub'" if depth else f" value='{number}'" if number else ""
                out.append(f"<li{kind}>" + inline(text) + "</li>")
            out.append(f"</{tag}>")
        if rows:
            out.append("<table>")
            for k, row in enumerate(rows):
                tag = "th" if k == 0 else "td"
                out.append("<tr>" + "".join(f"<{tag}>{inline(c)}</{tag}>" for c in row) + "</tr>")
            out.append("</table>")
        para, items, rows = [], [], []

    code = None
    for raw in lines:
        line = raw.rstrip("\n")
        if line.startswith("```"):
            flush()
            if code is not None:
                out.append("<pre>" + html.escape("\n".join(code), quote=False) + "</pre>")
            code = [] if code is None else None
            continue
        if code is not None:
            code.append(line)
            continue
        if not line.strip():
            flush()
            continue
        if line.startswith("# "):
            flush()
            chapter += 1
            section = 0
            title = line[2:].strip()
            anchor = f"c{chapter}"
            toc.append((1, f"{chapter}", title, anchor))
            out.append(f"<h1 id='{anchor}'><span class='n'>{chapter}</span>{inline(title)}</h1>")
        elif line.startswith("## "):
            flush()
            section += 1
            title = line[3:].strip()
            anchor = f"c{chapter}s{section}"
            toc.append((2, f"{chapter}.{section}", title, anchor))
            out.append(f"<h2 id='{anchor}'><span class='n'>{chapter}.{section}</span>{inline(title)}</h2>")
        elif line.startswith("### "):
            flush()
            out.append(f"<h3>{inline(line[4:].strip())}</h3>")
        elif m := re.match(r"!\[(.*)\]\((.*)\)", line):
            flush()
            src = picture(m.group(2))
            if src:
                figure += 1
                small = " class='small'" if m.group(2) in SMALL else ""
                out.append(f"<figure{small}><img src='{src}'><figcaption><b>{WORDS['figure']} {figure}.</b> "
                           f"{inline(m.group(1))}</figcaption></figure>")
        elif line.startswith("> "):
            flush()
            out.append("<div class='note'>" + inline(line[2:]) + "</div>")
        elif line.startswith("|"):
            if para or items:
                flush()
            cells = [c.strip() for c in line.strip().strip("|").split("|")]
            if not all(re.fullmatch(r"-+", c) for c in cells):
                rows.append(cells)
        elif m := re.match(r"\s*(?:-|(\d+)\.) ", line):
            if para:
                out.append("<p>" + inline(" ".join(para)) + "</p>")
                para = []
            depth = 1 if line.startswith("  ") else 0
            items.append((depth, line[m.end():], m.group(1)))
        else:
            if items and raw.startswith("  "):
                d, t, n = items[-1]
                items[-1] = (d, t + " " + line.strip(), n)
            else:
                para.append(line.strip())
    flush()
    return out, toc


# name: file of raw/, and the part of it to keep
FULL = (0, 0, 1, 0.78)
FIGURES = {
    "finestra-report": ("report-finestra",), "pagina-report": ("report-pagina-1",),
    "versione": ("versione",), "script": ("script", FULL),
    "finestra-serie": ("m-serie-fit-finestra",), "serie-fit": ("m-serie-fit",), "serie-tabella": ("m-serie-tabella",), "serie-tafel": ("m-serie-tafel",),
    "foglio-filtrato": ("filtrato",),
    "unisci-fogli": ("unisci",),
    "pivot": ("pivot",),
    "pivot-foglio": ("pivot_foglio",),
    "finestra": ("1-foglio-unita", FULL), "importa": ("0-importazione",), "colonna": ("15-costanti-nella-colonna",),
    "costanti": ("14-costanti", (0, 0, 0.62, 0.45)), "precisione": ("18-precisione",),
    "cursori": ("32-cursori",), "menu": ("33-menu-grafico",), "caratteri": ("34-caratteri",),
    "proprieta": ("43-proprieta",), "singola": ("45-singola-7pt",), "intervallo": ("48-intervallo-assi",),
    "esporta": ("21-esporta-immagine",), "layout": ("37-layout-quadrato",), "xrd": ("p-xrd",), "raman": ("p-raman",), "finestra-layout": ("36-finestra-layout",),
    "nyquist": ("2-impedenza-nyquist",), "excel": ("36-importa-excel",), "mcp-json": ("mcp/json",), "mcp-consenso": ("mcp/consenso",), "riquadro": ("g-riquadro",), "interrotto": ("g-interrotto",), "mappa": ("g-mappa",), "spazio": ("g-3d-superficie",), "affiancate": ("g-3d-affiancate",), "banda": ("m-banda",), "gruppi": ("m-gruppi",), "filtro": ("m-filtro-rete-finestra",), "duevie": ("m-duevie",), "pca": ("m-pca-punteggi",), "confronto": ("m-confronto",), "globale": ("m-globale",), "batteria": ("m-batteria-cicli",), "dqdv": ("m-batteria-dqdv",), "finestra-randles": ("m-randles-finestra",), "koutecky": ("m-koutecky",), "ripeti": ("87-ripeti",), "spettri": ("81-nyquist-sovrapposti",), "kk": ("4-impedenza-kk", FULL), "voltammetria": ("5-voltammetria",),
    "tafel": ("6-tafel",), "butler": ("7-butler-volmer",), "tarature": ("24-tarature",), "retta-taratura": ("34-retta-di-taratura",), "retta-interno": ("34-retta-standard-interno",), "tabella-aree": ("35-tabella-aree",),
    "cromatografia": ("26-cromatografia-concentrazioni",), "elettrodo": ("31-cambia-elettrodo",),
    "calcolatrice": ("41-calcolatrice",), "tavola": ("42-tavola-periodica",),
    "esempio": ("../../esempi/cella-a-combustibile",),
}
# The pictures of small windows: not stretched across the page.
SMALL = {"gruppi", "duevie", "pca", "caratteri", "menu", "singola", "intervallo", "elettrodo", "calcolatrice", "finestra-layout", "precisione", "colonna", "proprieta", "importa", "cursori", "interrotto", "mappa", "spazio", "affiancate", "banda", "confronto", "globale", "batteria", "dqdv", "finestra-randles", "koutecky", "unisci-fogli", "pivot", "finestra-serie", "serie-fit", "serie-tafel", "versione", "pagina-report"}


def table_of(kind):
    """The functions or the constants of the formulas, as Markdown rows."""
    with open(os.path.join(ROOT, "src", "core", "expr.cpp"), encoding="utf-8") as f:
        text = f.read()
    word = r'"((?:[^"\\]|\\.)*)"'
    if kind == "constants":
        part = text[text.index("kConstants = {"):]
        part = part[:part.index("\n};")]
        rows = re.findall(r"\{" + word + r",\s*([^,]+),\s*" + word + r",\s*" + word + r"\}", part)
        values = {"std::numbers::pi": "3.14159265…", "std::numbers::e": "2.71828182…", "kNaN": "—", "HUGE_VAL": "∞"}
        out = ["| Nome | Valore | Unità | Descrizione |", "|---|---|---|---|"]
        return out + [f"| `{n}` | {values.get(v, v)} | {u} | {d} |" for n, v, u, d in rows]
    part = text[text.index("functionList() {"):]
    part = part[:part.index("\n    };")]
    out, last = [], None
    for _, sign, group, what in re.findall(r"\{" + word + r",\s*" + word + r",\s*" + word + r",\s*" + word + r"\}", part):
        if group != last:
            out += ["", f"## {group}", "", "| Funzione | Che cosa dà |", "|---|---|"]
            last = group
        sign = sign.replace('\\"', '"')
        out.append(f"| `{sign}` | {what} |")
    return out


CSS = """
@page { size: A4; margin: 18mm 16mm 18mm 16mm;
  @bottom-center { content: counter(page); font: 9pt 'Helvetica Neue', Helvetica, sans-serif; color: #8a93a3; } }
body { font: 10.5pt/1.5 'Helvetica Neue', Helvetica, Arial, sans-serif; color: #1d2433; }
.cover { height: 250mm; display: flex; flex-direction: column; justify-content: center; align-items: center;
  text-align: center; page-break-after: always; }
.cover img { width: 46mm; margin-bottom: 10mm; }
.cover h1 { font-size: 38pt; margin: 0; border: none; color: #1d2433; page-break-before: avoid; }
.cover .sub { font-size: 16pt; color: #5b6476; margin-top: 4mm; }
.cover .ver { font-size: 12pt; color: #2f6fd0; margin-top: 14mm; }
.toc { page-break-after: always; }
.toc h1 { page-break-before: avoid; }
.toc a { color: #1d2433; text-decoration: none; }
.toc .l1 { font-weight: 600; margin-top: 2.5mm; }
.toc .l2 { margin-left: 8mm; color: #3a4356; font-size: 9.5pt; }
.toc .l1 span, .toc .l2 span { display: inline-block; width: 10mm; color: #2f6fd0; }
h1 { font-size: 20pt; color: #1d2433; border-bottom: 2px solid #2f6fd0; padding-bottom: 2mm;
  page-break-before: always; margin-top: 0; }
h2 { font-size: 13.5pt; color: #2f6fd0; margin-top: 7mm; page-break-after: avoid; }
h3 { font-size: 11pt; margin: 5mm 0 1.5mm; page-break-after: avoid; }
h1 .n, h2 .n { color: #2f6fd0; margin-right: 4mm; }
p { margin: 2mm 0; text-align: justify; hyphens: auto; }
ul { margin: 2mm 0 2mm 0; padding-left: 6mm; }
li { margin: 1mm 0; }
ol li.sub { list-style-type: disc; }
li.sub { margin-left: 6mm; list-style: circle; }
code { font: 9.5pt Menlo, monospace; background: #eef1f6; padding: 0 1mm; border-radius: 1mm; }
pre { font: 9pt Menlo, monospace; background: #eef1f6; padding: 2.5mm 3mm; border-radius: 1mm; white-space: pre-wrap; break-inside: avoid; }
table { border-collapse: collapse; width: 100%; margin: 3mm 0; font-size: 9.5pt; }
tr { page-break-inside: avoid; }
thead { display: table-header-group; }
th { background: #2f6fd0; color: white; text-align: left; padding: 1.5mm 2mm; }
td { border-bottom: 1px solid #dde2ea; padding: 1.4mm 2mm; vertical-align: top; }
figure { margin: 4mm 0; page-break-inside: avoid; text-align: center; }
figure img { width: 100%; border: 1px solid #d5dae3; border-radius: 1.5mm; }
figure.small img { width: auto; max-width: 100%; max-height: 95mm; }
figcaption { font-size: 9pt; color: #5b6476; margin-top: 1.5mm; text-align: left; }
.note { background: #eef4fd; border-left: 3px solid #2f6fd0; padding: 2mm 3mm; margin: 3mm 0; font-size: 9.5pt; }
"""


def main():
    os.makedirs(IMG, exist_ok=True)
    with open(os.path.join(HERE, WORDS["md"]), encoding="utf-8") as f:
        lines = []
        for line in f.read().replace("{{version}}", VERSION).split("\n"):
            lines += table_of(line[2:-2]) if line in ("{{functions}}", "{{constants}}") else [line]
        body, toc = convert(lines)
    icon = os.path.relpath(os.path.join(HERE, "..", "..", "resources", "icon", "singularity.png"), HERE)
    parts = [f"<!DOCTYPE html><html lang='{WORDS['lang']}'><head><meta charset='utf-8'><title>{WORDS['title']}</title>",
             f"<style>{CSS}</style></head><body>",
             f"<div class='cover'><img src='{icon}'><h1>Singularity</h1>",
             f"<div class='sub'>{WORDS['sub']}</div>",
             f"<div class='ver'>{WORDS['version']} {html.escape(VERSION)}</div></div>",
             f"<div class='toc'><h1>{WORDS['contents']}</h1>"]
    for level, number, title, anchor in toc:
        parts.append(f"<div class='l{level}'><a href='#{anchor}'><span>{number}</span>{inline(title)}</a></div>")
    parts.append("</div>")
    parts += body
    parts.append("</body></html>")
    page = os.path.join(HERE, WORDS["html"])
    with open(page, "w", encoding="utf-8") as f:
        f.write("\n".join(parts))
    pdf = os.path.join(ROOT, "docs", "Manuale-Singularity.pdf")
    subprocess.run([CHROME, "--headless=new", "--disable-gpu", "--no-pdf-header-footer",
                    "--allow-file-access-from-files", f"--print-to-pdf={pdf}", "file://" + page],
                   check=True, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    print(pdf, os.path.getsize(pdf) // 1024, "KB")


if __name__ == "__main__":
    main()
