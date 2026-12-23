"""The project open in Singularity, from a Python script.

    import singularity as sg

    data = sg.sheet("Discharge")
    data["Power [mW]"] = data["Voltage"] * data["Current"]
    sg.plot(data, "Power").save("power.png")

Columns are found by short name (A, B...) or by long name. They come as numpy
arrays if numpy is installed, otherwise as lists. An empty cell is NaN.

Only the standard library is needed (Python 3.8 or later). Scripts talk to the
window that started them through their own pipes: no network, no files.
"""
import base64
import json
import math
import os
import re
import sys
import threading
import traceback

try:
    import numpy as _np
except Exception:  # not there, or broken: lists do
    _np = None

__all__ = ["SingularityError", "Sheet", "Graph", "Fit", "sheet", "sheets", "new_sheet", "import_file",
           "graph", "graphs", "plot", "fit", "constants", "set_constant", "note", "log", "call", "project"]


class SingularityError(Exception):
    """What was asked cannot be done; the message says why."""


# ------------------------------------------------------------------- the pipes

_in = _out = None
_lock = threading.RLock()


def _send(message):
    data = json.dumps(message).encode("ascii") + b"\n"
    with _lock:
        _out.write(data)
        _out.flush()


def _ask(name, arguments):
    if _out is None:
        raise SingularityError("Questo modulo funziona negli script avviati da Singularity.")
    with _lock:
        _send({"call": name, "arguments": arguments})
        line = _in.readline()
    if not line:
        os._exit(1)  # the window has gone
    answer = json.loads(line)
    if answer.get("error"):
        raise SingularityError(answer.get("text", ""))
    return answer


def call(tool, **arguments):
    """Any of the tools of Singularity, with its own arguments: the answer as a
    dictionary, or as text. The help of the Script menu lists them."""
    answer = _ask(tool, {k: _plain(v) for k, v in arguments.items() if v is not None})
    if "image" in answer:
        return base64.b64decode(answer["image"])
    text = answer.get("text", "")
    try:
        return json.loads(text)
    except ValueError:
        return text


def _plain(v):
    """v as JSON can write it: numpy, pandas and dates too; NaN is an empty cell."""
    if v is None or isinstance(v, (bool, str, int)):
        return v
    if isinstance(v, float):
        return float(v) if math.isfinite(v) else None
    if isinstance(v, (Sheet, Graph)):
        return v.name
    if isinstance(v, dict):
        return {str(k): _plain(x) for k, x in v.items()}
    if hasattr(v, "tolist"):  # numpy arrays and numbers, pandas columns
        return _plain(v.tolist())
    if hasattr(v, "to_list"):
        return _plain(v.to_list())
    if isinstance(v, complex):
        raise TypeError("I numeri complessi non si possono scrivere in un foglio: usa la parte reale e quella immaginaria.")
    if hasattr(v, "isoformat"):
        return v.isoformat()
    if hasattr(v, "__iter__"):
        return [_plain(x) for x in v]
    return float(v)  # fractions, decimals


def _values(v):
    if isinstance(v, str) or not (hasattr(v, "__iter__") or hasattr(v, "tolist")):
        raise TypeError("I valori di una colonna devono essere una sequenza.")
    v = _plain(v)
    if not isinstance(v, list) or any(isinstance(x, (list, dict)) for x in v):
        raise TypeError("I valori di una colonna devono essere una sequenza semplice, a una dimensione.")
    return [int(x) if isinstance(x, bool) else x for x in v]


# ------------------------------------------------------------------- sheets

_ROLES = {"x": "X", "y": "Y", "z": "Z", "xerr": "errore_x", "yerr": "errore_y", "label": "etichetta"}


def _pick(table, value, what):
    if value is None:
        return None
    if value in table:
        return table[value]
    if value in table.values():
        return value
    raise ValueError("%s: %r. Sono ammessi: %s." % (what, value, ", ".join(table)))


def _header(text):
    """'Current [mA]' -> ('Current', 'mA'); without brackets the unit is None."""
    m = re.fullmatch(r"\s*(.*?)\s*\[([^\[\]]*)\]\s*", str(text))
    return (m.group(1), m.group(2).strip()) if m else (str(text).strip(), None)


def _fields(name=None, unit=None, comment=None, role=None):
    f = {"nome": name, "unita": unit, "commento": comment, "ruolo": _pick(_ROLES, role, "Ruolo")}
    return {k: v for k, v in f.items() if v is not None}


def _number(x):
    if isinstance(x, (int, float)):
        return float(x)
    try:  # a complex number is a text here; DIV/0 is no number
        c = complex(x.replace(" ", "").replace("i", "j"))
        return c if c.imag else c.real
    except (ValueError, AttributeError):
        return math.nan


def _array(column):
    v = column["valori"]
    if column.get("testo"):
        return list(v)
    v = [_number(x) for x in v]
    return _np.array(v) if _np is not None else v


class Sheet:
    """A sheet: s["A"] reads a column, s["Name [unit]"] = values writes it."""

    def __init__(self, name):
        self._name = name

    @property
    def name(self):
        return self._name

    @name.setter
    def name(self, new):
        call("rinomina", nome=self._name, nuovo_nome=new)
        self._name = new

    def __repr__(self):
        return "<Sheet %r>" % self._name

    def _describe(self):
        return call("leggi_foglio", foglio=self._name, da_riga=2 ** 31 - 2)

    @property
    def columns(self):
        """The columns: dictionaries with short name, name, unit, formula..."""
        return [{"short": c["colonna"], "name": c.get("nome", ""), "unit": c.get("unita", ""), "comment": c.get("commento", ""),
                 "formula": c.get("formula", ""), "text": bool(c.get("testo"))} for c in self._describe()["colonne"]]

    def __len__(self):
        return self._describe()["righe_totali"]

    def __iter__(self):
        return iter(c["short"] for c in self.columns)

    def _find(self, name):
        name, _ = _header(name)
        columns = self.columns
        for c in columns:
            if c["short"] == name:
                return c
        for c in columns:
            if name and name.lower() in (c["name"].lower(), c["short"].lower()):
                return c
        return None

    def __contains__(self, name):
        return self._find(name) is not None

    def __getitem__(self, name):
        name, _ = _header(name)
        return _array(call("leggi_foglio", foglio=self._name, colonne=[name], tutte=True)["colonne"][0])

    def __setitem__(self, name, values):
        self.set(name, values)

    def set(self, name, values, unit=None, comment=None, role=None):
        """Writes a column: that one if it is there, otherwise a new one."""
        long, own = _header(name)
        unit = own if unit is None else unit
        values = _values(values)
        found = self._find(long)
        if found:
            call("modifica_colonna", foglio=self._name, colonna=found["short"], formula="", valori=values, **_fields(None, unit, comment, role))
        else:
            call("aggiungi_colonne", foglio=self._name, colonne=[dict(_fields(long, unit, comment, role), valori=values)])
        return self

    def formula(self, name, formula, unit=None, comment=None, role=None):
        """Gives a column a formula of Singularity: it follows the other columns."""
        long, own = _header(name)
        unit = own if unit is None else unit
        found = self._find(long)
        if found:
            call("modifica_colonna", foglio=self._name, colonna=found["short"], formula=formula, **_fields(None, unit, comment, role))
        else:
            call("aggiungi_colonne", foglio=self._name, colonne=[dict(_fields(long, unit, comment, role), formula=formula)])
        return self

    def unit(self, name):
        found = self._find(name)
        if not found:
            raise SingularityError("Nel foglio «%s» non c'è la colonna «%s»." % (self._name, name))
        return found["unit"]

    def delete(self, *names):
        """Deletes the columns with these names; without names, the whole sheet."""
        if names:
            call("elimina_colonne", foglio=self._name, colonne=[_header(n)[0] for n in names])
        else:
            call("elimina", nome=self._name)

    def to_dict(self):
        """Every column, by its long name (by the short one if it has none)."""
        out = {}
        for c in call("leggi_foglio", foglio=self._name, tutte=True)["colonne"]:
            key = c.get("nome") or c["colonna"]
            out[key if key not in out else c["colonna"]] = _array(c)
        return out

    def to_pandas(self):
        import pandas
        return pandas.DataFrame(self.to_dict())

    def save(self, path):
        """Exports the sheet: .txt or .csv."""
        call("esporta_foglio", foglio=self._name, percorso=os.path.abspath(path))


def _names():
    return _ask("_names", {})["names"]


def sheets():
    """Every sheet of the project."""
    return [Sheet(n) for n in _names()["sheets"]]


def sheet(name=None):
    """A sheet by name; without a name, the one used last."""
    if name is None:
        name = _names()["current"]
        if not name:
            raise SingularityError("Nel progetto non c'è un foglio aperto: indica il nome.")
    s = Sheet(str(name))
    s._name = s._describe()["foglio"]  # as it is written; an error if there is none
    return s


def new_sheet(name, columns):
    """A new sheet from a dictionary {"Name [unit]": values} or a DataFrame."""
    made = []
    for key, values in columns.items():
        long, unit = _header(key)
        made.append(dict(_fields(long, unit), valori=_values(values)))
    return Sheet(call("crea_foglio", nome=str(name), colonne=made)["foglio"])


def import_file(path, decimal=None, skip=None):
    """Imports a text, CSV or Excel file in a new sheet."""
    return Sheet(call("importa_dati", percorso=os.path.abspath(path), decimale=decimal, salta_righe=skip)["foglio"])


# ------------------------------------------------------------------- graphs

_STYLES = {"line": "linea", "points": "simboli", "both": "linea_simboli", "columns": "colonne"}


def _axis(title, log, limits):
    a = {}
    if title is not None:
        a["titolo"] = title
    if log is not None:
        a["log"] = bool(log)
    if limits is not None:
        a["min"], a["max"] = limits
    return a or None


class Graph:
    def __init__(self, name):
        self.name = name

    def __repr__(self):
        return "<Graph %r>" % self.name

    def add(self, sheet, *ys, x=None, style="line", color=None, label=None, right=None, yerr=None):
        """Adds curves: the columns ys of a sheet."""
        call("modifica_grafico", grafico=self.name, serie=_series(sheet, ys, x, style, color, label, right, yerr))
        return self

    def set(self, title=None, xlabel=None, ylabel=None, xlog=None, ylog=None, xlim=None, ylim=None, legend=None, grid=None, size=None):
        """The look; size is "single" or "double" (columns of a paper)."""
        call("modifica_grafico", grafico=self.name, titolo=title, x=_axis(xlabel, xlog, xlim), y=_axis(ylabel, ylog, ylim), legenda=legend, griglia=grid,
             dimensione=_pick({"single": "singola", "double": "doppia"}, size, "Dimensione"))
        return self

    def save(self, path, dpi=None):
        """Exports the graph: .png, .jpg, .svg or .pdf."""
        call("esporta_grafico", nome=self.name, percorso=os.path.abspath(path), dpi=dpi)
        return self

    def delete(self):
        call("elimina", nome=self.name)


def _series(sheet, ys, x, style, color, label, right, yerr):
    if not ys:
        raise TypeError("Indica almeno una colonna Y.")
    out = []
    for y in ys:
        s = {"foglio": str(sheet.name if isinstance(sheet, Sheet) else sheet), "y": _header(y)[0], "x": x and _header(x)[0], "stile": _pick(_STYLES, style, "Stile"),
             "colore": color, "nome": label, "asse_destro": right, "errore": yerr and _header(yerr)[0]}
        out.append({k: v for k, v in s.items() if v is not None})
    return out


def plot(sheet, *ys, x=None, style="line", color=None, label=None, right=None, yerr=None, name=None, **look):
    """A new graph of the columns ys; the other arguments are those of Graph.set."""
    g = Graph(call("crea_grafico", nome=name or "", serie=_series(sheet, ys, x, style, color, label, right, yerr))["grafico"])
    return g.set(**look) if look else g


def graphs():
    return [Graph(n) for n in _names()["graphs"]]


def graph(name):
    if name not in _names()["graphs"]:
        raise SingularityError("Non c'è un grafico «%s»." % name)
    return Graph(name)


# ------------------------------------------------------------------- the rest

class Fit(dict):
    """The parameters of a fit, {name: value}; errors has theirs, r2 is R²."""

    def __init__(self, answer):
        super().__init__((p["nome"], p["valore"]) for p in answer["parametri"])
        self.errors = {p["nome"]: p["errore"] for p in answer["parametri"]}
        self.r2 = answer.get("r2")
        self.formula = answer["formula"]
        self.points = answer["punti"]
        self.warning = answer.get("attenzione", "")

    def __str__(self):
        return self.formula + "\n" + "\n".join("%s = %s ± %s" % (k, _g(v), _g(self.errors[k])) for k, v in self.items()) + "\nR² = %s" % _g(self.r2)


def _g(v):
    return "-" if v is None else "%.6g" % v


def fit(sheet, y, model="linear", x=None, degree=None, **start):
    """Fits a column: model is "linear", "polynomial", the name of a ready one or
    a formula in x, as "a*exp(-x/t)+c", with its starting values: a=1, t=10, c=0."""
    model = {"linear": "lineare", "polynomial": "polinomio"}.get(model, model)
    return Fit(call("fit", foglio=sheet, y=_header(y)[0], x=x and _header(x)[0], modello=model, grado=degree, iniziali=start or None))


def constants():
    """The constants of the project: {name: (value, unit)}."""
    return {k: tuple(v) for k, v in _ask("_constants", {})["constants"].items()}


def set_constant(name, value, unit=""):
    """Adds a constant, $name in the formulas. One already there is not changed."""
    call("costante", nome=str(name).lstrip("$"), valore=float(value), unita=unit)


def note(name, text):
    """Writes a note of the project: a new one, or in place of what it says."""
    call("scrivi_nota", nota=str(name), testo=str(text))


def log(title, text=""):
    """Writes in the panel of the results."""
    _ask("_log", {"title": str(title), "text": str(text)})


def project():
    """Everything there is in the project, as a dictionary."""
    return call("progetto")


# ------------------------------------------------------------------- the start

class _Printed:
    """sys.stdout and sys.stderr: the lines go to the window."""
    encoding = "utf-8"
    errors = "replace"

    def __init__(self, kind):
        self._kind = kind
        self._kept = ""

    def write(self, text):
        if not isinstance(text, str):
            raise TypeError("write() argument must be str")
        with _lock:
            self._kept += text
            if "\n" in text or len(self._kept) > 4000:
                self.flush()
        return len(text)

    def writelines(self, lines):
        for text in lines:
            self.write(text)

    def flush(self):
        with _lock:
            if self._kept:
                kept, self._kept = self._kept, ""
                _send({self._kind: kept})

    def isatty(self):
        return False

    def writable(self):
        return True

    def readable(self):
        return False

    def fileno(self):
        return 1 if self._kind == "out" else 2


def _main():
    global _in, _out
    # The pipes of the window move away from 0 and 1: what programs or libraries
    # write there by themselves cannot mix with the messages.
    _in = os.fdopen(os.dup(0), "rb")
    _out = os.fdopen(os.dup(1), "wb")
    nothing = os.open(os.devnull, os.O_RDONLY)
    os.dup2(nothing, 0)
    os.dup2(2, 1)
    sys.stdin = open(os.devnull)
    sys.stdout, sys.stderr = _Printed("out"), _Printed("err")

    path, name, folder = sys.argv[1:4]
    if folder:
        sys.path.append(folder)  # modules next to the project
    sys.argv = [name]
    import types
    main = types.ModuleType("__main__")
    main.__file__ = path
    sys.modules["__main__"] = main
    code = 0
    try:
        with open(path, encoding="utf-8") as f:
            source = f.read()
        exec(compile(source, path, "exec"), main.__dict__)
    except SystemExit as e:
        code = e.code if isinstance(e.code, int) else 0 if e.code is None else 1
        if code and not isinstance(e.code, int):
            print(e.code, file=sys.stderr)
    except BaseException as e:
        code = 1
        own = [f for f in traceback.extract_tb(e.__traceback__) if f.filename != __file__]
        lines = [f.lineno for f in own if f.filename == path]
        if isinstance(e, SyntaxError) and e.filename == path:
            lines.append(e.lineno)
        text = "" if isinstance(e, SyntaxError) and not own else "Traceback:\n" + "".join(traceback.format_list(own))
        text += str(e) if type(e) is SingularityError else "".join(traceback.format_exception_only(type(e), e))
        sys.stderr.write(text.replace(path, name).rstrip("\n") + "\n")
        if lines:
            _send({"line": lines[-1]})
    # threads that are not daemons end first, as in any script
    for t in threading.enumerate():
        if t is not threading.current_thread() and not t.daemon:
            t.join()
    sys.stdout.flush()
    sys.stderr.flush()
    import atexit
    atexit._run_exitfuncs()
    sys.stdout.flush()
    os._exit(code & 0xFF)
