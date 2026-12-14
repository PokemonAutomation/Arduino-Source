# BDSP blink debugging scripts

Offline tools for the files the BDSP RNG programs save in developer mode. Turn the files on in
**Game Settings → RNG Debugging** (shown only in developer mode). They are written under the
program's user files folder, and the log prints each folder.

| Setting | Writes |
|---|---|
| Save eye locator crops | `DebugDumps/EyeLocator/<time>/<label>/{ref,det}-<ms>.png` |
| Save blink recovery records | `DebugDumps/BlinkRecovery/<time>/`: `summary.txt`, `<label>.csv`, `streams.csv`, `scene.png` |
| Save blink watcher crops | `DebugDumps/BlinkRecovery/<time>/crops/<label>/<epoch ms>.png` |

The scripts need the packages in `../requirements.txt` (OpenCV, which brings numpy).

## Blink recovery records

    python blink_report.py <record folder> [seconds per row]
    python crops_at.py <record folder> <label> <seconds> [half window]

`blink_report.py` writes `report.png` into the record folder. For each eye, it draws how deep
the eye's match fell over time, the threshold, the blinks read (green), and the blinks the saved
state predicts (blue). Disagreements are boxed in red and listed with the deepest dip near each:

- *predicted, saw none* with no dip: the eye did not blink visibly, or the state is wrong. With a
  dip under the threshold: the threshold missed it.
- *saw, predicted none*: a blink was read that did not happen. Look at its frames with `crops_at.py`.
- *wrong single/double*: two blinks were paired or split wrongly.

`crops_at.py` needs "Save blink watcher crops". It writes a sheet of every frame around a
moment, with its match score; frames read as a closed eye are outlined in red.

`blink_common.py` holds the shared loaders and copies of the program's blink rules.

## Eye locator dumps

    python locator_report.py <EyeLocator dump folder>/<label>

Replays the crops through `eyeloc.py`, a Python copy of `PokemonBDSP_EyeLocator.cpp`, and writes
`locator_report.png`: the reference frame with the located eye, the change threshold for each
pixel, the changed pixels over time with each event, and the strongest frame of each event.
A blink that shows in the timeline but not in the mask means the threshold is too high there.

`eyeloc.py` must match the C++. Update it whenever the locator changes.
