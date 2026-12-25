# Audio import fixtures

The [audio corpus](Audio/) contains original stereo silence and test pulses at 48 kHz, generated locally for Dune under the [project license](../../LICENSE). No recordings or third-party assets are included. Use an 8 KiB fuzz input limit so every seed fits.

| File | Construction | Expected output |
| --- | --- | --- |
| [Silence.wav](Audio/Silence.wav) | Python's `wave` module wrote a 16-bit stereo PCM header and 2,048 zero bytes. | 512 frames |
| [Silence.flac](Audio/Silence.flac) | Two 256-sample blocks of independent 16-bit constant-zero channels. STREAMINFO and a Vorbis comment block with vendor `Dune` and one `TITLE=Dune` entry occupy 68 bytes after the file signature. | 512 frames |
| [Silence.mp3](Audio/Silence.mp3) | An ID3v2.3 tag with title `Dune` and 113 zero padding bytes occupies 138 bytes including its header. Eight MPEG-1 Layer III frames follow. Each has header `FF FB 54 00` and 188 zero bytes. | 9,216 frames before any decoder trimming |
| [Pulse.flac](Audio/Pulse.flac) | Same metadata as Silence.flac, 16 independent 256-frame constant blocks. Left +0.5 in block 4, right −0.25 in block 8 (zero-based). | 4,096 frames, exact channel values |
| [Pulse.mp3](Audio/Pulse.mp3) | LAME 3.100, 128 kbps, stereo without Xing tag. | Allow MP3 encoder delay and padding |
| [Pulse.ogg](Audio/Pulse.ogg) | libvorbisenc 1.3.7 VBR −0.1, `TITLE=Dune`, serial 0x446e7502. Headers occupy 30 + 82 + 3,767 bytes. | 4,096 frames |
| [Pulse.opus](Audio/Pulse.opus) | Apple Opus at 96 kbps, five packets from CAF wrapped in Ogg, serial 0x446e7501. Decoder pre-skip 312, final granule 4,408. Headers occupy 19 + 20 bytes. | 4,096 frames |

The three lossy pulse inputs used 4,096 stereo frames with left +0.5 on [960, 1024) and right −0.25 on [2080, 2208). All other samples were zero. There are no songs or recordings. The encoders were only used to generate these files. Test the order and sign of the peaks, seek recovery, frame limits and matching file, memory, buffered and incremental reads.

[Audio.cpp](../Audio.cpp) checks the WAVE fixture in `Audio` and the compressed fixtures in `AudioCodecs`. The latter requires access to the operating system codecs on macOS. Metadata budgets in the tests match the exact field lengths above. Keep the fixture files unchanged when [running the fuzzer](../../Documentation/Development/Verification.md#import-fuzzing).
