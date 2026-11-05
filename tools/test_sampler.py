
from pathlib import Path
import msvcrt
import winsound

SAMPLES_DIR = Path(__file__).resolve().parent.parent / "samples"

samples = {}

for number in range(1, 6):
    files = sorted(SAMPLES_DIR.glob(f"pad{number}.wav*"))
    if files:
        samples[number] = files[0]

print("=== AUDIO SAMPLER ===")
print("Press keys 1-5 to play samples")
print("Press S to stop")
print("Press Q to quit")

while True:
    key = msvcrt.getwch().lower()

    if key == "q":
        winsound.PlaySound(None, 0)
        break

    if key == "s":
        winsound.PlaySound(None, 0)
        print("STOP")
        continue

    if key in "12345":
        number = int(key)

        if number not in samples:
            print(f"Pad {number}: no sample")
            continue

        file = samples[number]

        print(f"Playing: {file.name}")

        try:
            winsound.PlaySound(
                str(file),
                winsound.SND_FILENAME
                | winsound.SND_ASYNC
                | winsound.SND_NODEFAULT
            )
        except RuntimeError as error:
            print(f"Playback error: {error}")
