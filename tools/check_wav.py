
from pathlib import Path
import wave

SAMPLES_DIR = Path(__file__).resolve().parent.parent / "samples"

if not SAMPLES_DIR.exists():
    print("Samples directory not found!")
    raise SystemExit(1)

files = sorted(SAMPLES_DIR.glob("*.wav"))

if not files:
    print("No WAV files found!")
    raise SystemExit(1)

for file in files:
    print(f"\nChecking: {file.name}")

    try:
        with wave.open(str(file), "rb") as wav:
            channels = wav.getnchannels()
            sample_rate = wav.getframerate()
            sample_width = wav.getsampwidth()
            frames = wav.getnframes()
            duration = frames / sample_rate

            print(f"Channels: {channels}")
            print(f"Sample rate: {sample_rate} Hz")
            print(f"Bit depth: {sample_width * 8} bits")
            print(f"Duration: {duration:.2f} seconds")

            if (
                channels == 1
                and sample_rate == 44100
                and sample_width == 2
                and wav.getcomptype() == "NONE"
            ):
                print("RESULT: OK")
            else:
                print("RESULT: Needs conversion")

    except (wave.Error, EOFError, OSError) as error:
        print(f"RESULT: ERROR - {error}")
