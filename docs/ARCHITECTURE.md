# Singularity – architecture

Column-based analysis, calculation and graphing program in the spirit of Origin,
with a real unit/quantity system, written in C++20 + Qt 6 (Widgets, Svg).
User interface in Italian; code, comments and docs in English.

It absorbs two earlier tools:

- **IMPeDANCE** (Python/PySide6): EIS circuit simulation, CNLS fit, Lin-KK test.
- **Voltammetry peak integration** (Python/Tkinter): scan detection, background
  scan subtraction, linear/spline baseline, area, charge, peak height, FWHM.

Both are ported to C++ in the core and exposed twice: as quick analyses on the
selected worksheet columns (results go to new worksheets/graphs) and as full
interactive windows.

## Layers

```
src/core    pure C++ (no Qt): units, formula engine, worksheet model,
            text import, dense linear algebra, bounded least squares, splines
src/eis     circuits, CNLS fit, Lin-KK, initial guess          (uses core)
src/volt    scans, baseline, integration, peak metrics         (uses core)
src/chrom   chromatographic peaks (integration, Gaussian/EMG fit),
            calibration lines, concentrations, mole fractions  (uses core, volt)
src/stats   descriptive statistics, regressions, user-function
            nonlinear fit, smoothing, tests (t, ANOVA, correlation)
src/app     Qt GUI: project, worksheet windows, plot engine, dialogs,
            EIS, voltammetry and chromatography windows, calibrations,
            analysis menus
tests       sing-tests (ctest): core numerics checked against the Python tools
```

The core never includes Qt, so it is testable headless and reusable.

## Units

`Unit` = factor and offset to SI + dimension vector over the 7 SI base
quantities + display terms (e.g. `mV·s^-1`). Parsing accepts SI prefixes
(Y…y, `u` for µ), derived units (V, A, Ω/Ohm, F, S, H, C, W, J, Hz, Pa, M, L,
eV, Ah, Wh, …), `^`, superscripts, `/`, `·`, `*`, parentheses, `cm2`-style
exponents, `%`, `°`, `°C`.

Each column stores its values in its own unit. Formulas carry units through:
`*` and `/` combine units, `+`/`-`/comparisons convert the right operand into
the left one (error when dimensions differ), a plain number adapts to the other
operand's unit. Ratios that cancel fold their factor into the values
(`A/B` with mV and V gives a plain number). The destination column keeps a unit
typed by the user (the result is converted into it) or takes the result's unit.

## Formula language

Origin-like column formulas: `A*2 + sin(B)`, `col("Long name")`, `i` (row,
1-based), literals with units `5[mV]`, constants `pi`, `e`, `c_F`, `c_R`,
`c_kB`, `c_NA`, `c_e`, `c_h`, `c_c`, `c_eps0`, `c_g`. Row-wise math functions,
aggregates (NaN ignored), vector functions (`deriv`, `integ`, `trapz`,
`interp`, `smooth`, `cumsum`, `diff`, `linspace`, …), `if()`, `to(x,"unit")`.
Formula columns recalculate automatically in dependency order.

`C(1)` is one cell of a column, `$name` a constant of the project (its value
may itself be a formula). `followColumnNames` / `followConstantNames` rewrite
the formulas when a column or a constant changes name.

A column has a number format: float or signed integer, 16 to 128 bits. 128-bit
numbers and 64-bit integers are a `Quad` (two doubles, about 31 digits); the
evaluator is a template and runs on `Quad` when the result or a column it uses
needs it. Results that are not numbers (NaN, division by zero, complex) are
NaNs marked in their low bits (`Mark`), so graphs and statistics skip them;
the complex values are kept beside, in `Column::cx`.

A column of potentials may have a reference electrode (`ReferenceState`): it
keeps the values as measured, and `data` is always those plus a shift, so
conversions never add up errors. `syncReference` turns cells edited by hand
back into originals; formula columns take new originals at each recalculation.

## Numerics

- Linear least squares: Householder QR + one-sided Jacobi SVD with numpy's
  `lstsq` cut-off (`eps·max(m,n)`), so Lin-KK behaves as in IMPeDANCE.
- Nonlinear: bounded Levenberg–Marquardt with active set, forward-difference
  Jacobian, Jacobian column scaling (like scipy `x_scale="jac"`); EIS fits run
  in log10 of the parameters, as in IMPeDANCE.
- Cubic spline with scipy's default not-a-knot conditions (3 points → parabola).

Choices kept from IMPeDANCE (they come from real bugs): log10 fit, column
normalisation in Lin-KK, choice of M with the residual condition, noise-relative
KK verdict thresholds (1.5 / 2.5 / 0.1 %).

## Project file

`.sgp` = JSON: worksheets (columns with metadata, formulas and data) and graphs
(layers, axes, series bound to worksheet columns by stable ids).
