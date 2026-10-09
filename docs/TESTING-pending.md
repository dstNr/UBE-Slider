# Pending manual checks

Open checks from plan 1 that need a person and Outfit Studio. Results go into `docs/measurements/baseline.md`.

## Test data

The test data is not redistributable and is never committed. Unpack it to the git-ignored `testdata` folder in the
repo (or any other folder) and set `UBECOMP_TESTDATA` to that folder. Expected layout:

- `ube` - UBE 2.0 main archive
- `refs` - UBE conversion references (with feet reference fix)
- `shlh3ba` - Sav'Har Life Hunter 2K (3BA)
- `shlhube` - ZEN UBE patch for it

## Regenerate the outputs

From the repo root in `cmd` (set `P` to each of `Cuirass v2`, `Boots`, `Gloves`, `Pants`, `Shirt`, and `N` to
`cuirass`, `boots`, `gloves`, `pants`, `shirt` to match):

```bat
set R1=%UBECOMP_TESTDATA%\ube\0base\CalienteTools\Bodyslide
set R2=%UBECOMP_TESTDATA%\refs\CalienteTools\Bodyslide
set S3=%UBECOMP_TESTDATA%\shlh3ba\Sav'Har Life Hunter 2K\CalienteTools\BodySlide\ShapeData
mkdir "%UBECOMP_TESTDATA%\out"
build\ubeconv-cli.exe convert --root "%R1%" --root "%R2%" "%S3%\[Zen] - SHLH %P%\[Zen] - SHLH %P%.nif" "%UBECOMP_TESTDATA%\out\%N%.nif" "%UBECOMP_TESTDATA%\out\%N%.tri" "armor\Sav'Har Life Hunter\shlh_%N%.tri"
build\ubeconv-cli.exe clip --root "%R1%" --root "%R2%" "%S3%\[Zen] - SHLH %P%\[Zen] - SHLH %P%.nif" "%UBECOMP_TESTDATA%\out\%N%.nif"
```

Add `--cut 0.5` or `--cut 2.0` to `convert` to try another body cut distance (default 1.0).

## Visual check in Outfit Studio (Task 8, Step 6)

- [ ] `out\cuirass.nif` - focus on `Neck guard 2` (passes only through the improvement rule)
- [ ] `out\boots.nif` - focus on `Boots_-_Heel_Blade` (passes only through the relative tolerance)
- [ ] `out\gloves.nif`
- [ ] `out\pants.nif`
- [ ] `out\shirt.nif`

For each file:
1. Does it load?
2. Does the armor sit on the UBE body?
3. Is the UBE body cut cleanly where the 3BA body was cut (B7)? If not, try `--cut 0.5 / 1.0 / 2.0` and record the best value.
4. Are bones and weights present?

## Head items in game (B2)

- [ ] Head items (helmet, hood, mask) stay unconverted in v1. Check in game on a UBE character whether they clip.
