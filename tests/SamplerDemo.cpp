
#include <algorithm>
#include <atomic>
#include <conio.h>
#include <cstdint>
#include <filesystem>
#include <iomanip>
#include <iostream>
#include <string>
#include <thread>

#include "SampleManager.hpp"
#include "WavReader.hpp"
#include "AudioEngine.hpp"
#include "DspAudioOutput.hpp"
#include "PitchAudioOutput.hpp"
#include "WindowsAudioOutput.hpp"

namespace fs = std::filesystem;

static std::string SamplePath(
    const std::string& root, int pad)
{
    // Accept both filename variants.
    const std::string base =
        "pad" + std::to_string(pad) + ".wav";

    fs::path path = fs::path(root) / base;

    if (fs::exists(path)) {
        return path.string();
    }

    path = fs::path(root) / (base + ".wav");
    return path.string();
}

static void RegisterSamples(
    SampleManager& manager,
    const std::string& root)
{
    const char* names[] = {
        "Kick", "Snare", "HiHat", "Clap", "Loop"
    };

    for (uint8_t pad = 1; pad <= 5; ++pad) {
        manager.AssignSample({
            pad,
            names[pad - 1],
            SamplePath(root, pad)
        });
    }
}

static void PrintSamples(
    SampleManager& manager)
{
    WavReader reader;

    std::cout << "\n--- MICROSD SAMPLES ---\n";

    for (uint8_t pad = 1; pad <= 5; ++pad) {
        const Sample* sample =
            manager.GetSample(pad);

        if (!sample) {
            continue;
        }

        WavInfo info{};

        if (reader.ReadHeader(sample->path, info)) {
            const double seconds =
                static_cast<double>(info.dataSize) /
                (static_cast<double>(info.sampleRate) *
                 info.channels * (info.bitsPerSample / 8.0));

            std::cout
                << static_cast<int>(pad)
                << " | " << sample->name
                << " | " << info.sampleRate << " Hz"
                << " | " << info.channels << " ch"
                << " | " << std::fixed
                << std::setprecision(2)
                << seconds << " sec | OK\n";
        } else {
            std::cout
                << static_cast<int>(pad)
                << " | " << sample->name
                << " | FILE MISSING / INVALID\n";
        }
    }

    std::cout << "-----------------------\n";
}

int main()
{
    std::cout
        << "ESP32 AUDIO SAMPLER - WINDOWS DEMO\n"
        << "Enter microSD path (example D:/): ";

    std::string root = "C:/Projects/audio_sampler/samples";

    if (root.empty() ||
        !fs::exists(fs::path(root)) ||
        !fs::is_directory(fs::path(root))) {
        std::cerr << "SD CARD ERROR\n";
        return 1;
    }

    SampleManager samples;
    RegisterSamples(samples, root);
    PrintSamples(samples);

    WindowsAudioOutput windowsOutput;
    DspAudioOutput dsp(windowsOutput);
    PitchAudioOutput pitch(dsp);
    AudioEngine engine(pitch);

    dsp.SetGain(0.8f);
    dsp.SetFilterEnabled(false);

    int semitones = 0;
    bool filterEnabled = false;

    pitch.SetSemitones(0);

    std::thread playbackThread;
    std::atomic<bool> playbackFinished{true};

    // Stop existing audio and wait for the worker.
    auto StopCurrent = [&]() {
        if (playbackThread.joinable()) {
            engine.RequestStop();
            windowsOutput.CancelPlayback();
            playbackThread.join();
        }

        playbackFinished.store(true);
    };

    // Reclaim a completed thread.
    auto CollectFinished = [&]() {
        if (playbackFinished.load() &&
            playbackThread.joinable()) {
            playbackThread.join();
        }
    };

    std::cout
        << "\nCONTROLS\n"
        << "1-5   Play sample from beginning\n"
        << "SPACE Pause / Resume\n"
        << "X     Stop and reset\n"
        << "6     Toggle low-pass filter\n"
        << "A/D   Pitch down / up\n"
        << "S     Reset pitch\n"
        << "R     Rescan SD card files\n"
        << "Q     Quit\n\n";

    while (true) {
        CollectFinished();

        const int key = _getch();

        if (key == 'q' || key == 'Q') {
            StopCurrent();
            break;
        }

        // Pause or resume the current sound.
        if (key == ' ') {
            if (playbackFinished.load()) {
                std::cout << "Nothing is playing\n";
                continue;
            }

            if (windowsOutput.IsPaused()) {
                if (windowsOutput.ResumePlayback()) {
                    std::cout << "RESUMED\n";
                } else {
                    std::cout << "Resume failed\n";
                }
            } else {
                if (windowsOutput.PausePlayback()) {
                    std::cout << "PAUSED\n";
                } else {
                    std::cout << "Pause failed\n";
                }
            }

            continue;
        }

        // Completely stop playback.
        if (key == 'x' || key == 'X') {
            StopCurrent();
            std::cout << "STOPPED\n";
            continue;
        }

        // Rescan files.
        if (key == 'r' || key == 'R') {
            StopCurrent();
            RegisterSamples(samples, root);
            PrintSamples(samples);
            continue;
        }

        // Toggle LPF after current sound finishes.
        if (key == '6') {
            if (!playbackFinished.load()) {
                std::cout
                    << "Stop audio before changing DSP\n";
                continue;
            }

            filterEnabled = !filterEnabled;
            dsp.SetFilterEnabled(filterEnabled);

            std::cout
                << "LOW-PASS FILTER: "
                << (filterEnabled ? "ON" : "OFF")
                << "\n";

            continue;
        }

        // Simulated pitch encoder.
        if (key == 'a' || key == 'A' ||
            key == 'd' || key == 'D' ||
            key == 's' || key == 'S') {

            if (!playbackFinished.load()) {
                std::cout
                    << "Stop audio before changing pitch\n";
                continue;
            }

            if (key == 'a' || key == 'A') {
                semitones = std::max(-12, semitones - 1);
            } else if (key == 'd' || key == 'D') {
                semitones = std::min(12, semitones + 1);
            } else {
                semitones = 0;
            }

            pitch.SetSemitones(semitones);

            std::cout
                << "PITCH: "
                << (semitones >= 0 ? "+" : "")
                << semitones << " semitones\n";

            continue;
        }

        // Play one of the five assigned samples.
        if (key >= '1' && key <= '5') {
            const uint8_t pad =
                static_cast<uint8_t>(key - '0');

            const Sample* sample =
                samples.GetSample(pad);

            if (!sample) {
                std::cout << "Pad not assigned\n";
                continue;
            }

            // Stop the previous sample if needed.
            StopCurrent();

            // Make an independent copy for the worker.
            const Sample selected = *sample;

            windowsOutput.PrepareNewPlayback();
            playbackFinished.store(false);

            std::cout
                << "\nPLAY PAD "
                << static_cast<int>(pad)
                << " | " << selected.name
                << " | PITCH "
                << (semitones >= 0 ? "+" : "")
                << semitones
                << " | LPF "
                << (filterEnabled ? "ON" : "OFF")
                << "\n";

            playbackThread = std::thread(
                [&, selected]() {
                    const bool success =
                        engine.Play(selected);

                    if (windowsOutput.WasSuccessful()
                        && success) {
                        std::cout
                            << "PLAYBACK FINISHED\n";
                    } else {
                        std::cout
                            << "PLAYBACK STOPPED OR FAILED\n";
                    }

                    playbackFinished.store(true);
                }
            );

            continue;
        }
    }

    std::cout << "Demo finished\n";
    return 0;
}
