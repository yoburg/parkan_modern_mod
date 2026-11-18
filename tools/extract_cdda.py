"""Извлечение CD-Audio дорожек из образа BIN/CUE в WAV (44100 Гц, 16 бит, стерео).

Использование: python tools/extract_cdda.py <путь_к.cue> <выходная_папка>
"""
import os
import re
import struct
import sys

SECTOR_SIZE = 2352
FRAMES_PER_SEC = 75


def msf_to_sector(msf: str) -> int:
    m, s, f = map(int, msf.split(":"))
    return (m * 60 + s) * FRAMES_PER_SEC + f


def parse_cue(cue_path: str):
    base_dir = os.path.dirname(os.path.abspath(cue_path))
    bin_path = None
    tracks = []
    cur = None
    for raw in open(cue_path, encoding="utf-8", errors="replace"):
        line = raw.strip()
        if line.upper().startswith("FILE "):
            m = re.match(r'FILE\s+"([^"]+)"', line, re.I)
            if m:
                bin_path = os.path.join(base_dir, m.group(1))
        elif line.upper().startswith("TRACK "):
            parts = line.split()
            cur = {"num": int(parts[1]), "type": parts[2].upper(), "index01": None}
            tracks.append(cur)
        elif line.upper().startswith("INDEX 01") and cur is not None:
            cur["index01"] = msf_to_sector(line.split()[2])
    return bin_path, tracks


def write_wav(out_path: str, pcm_data: bytes):
    n = len(pcm_data)
    header = struct.pack(
        "<4sI4s4sIHHIIHH4sI",
        b"RIFF", 36 + n, b"WAVE",
        b"fmt ", 16, 1, 2, 44100, 44100 * 4, 4, 16,
        b"data", n,
    )
    with open(out_path, "wb") as f:
        f.write(header)
        f.write(pcm_data)


def main():
    cue_path, out_dir = sys.argv[1], sys.argv[2]
    bin_path, tracks = parse_cue(cue_path)
    total_sectors = os.path.getsize(bin_path) // SECTOR_SIZE
    os.makedirs(out_dir, exist_ok=True)

    with open(bin_path, "rb") as bf:
        for i, tr in enumerate(tracks):
            if tr["type"] != "AUDIO":
                continue
            start = tr["index01"]
            end = tracks[i + 1]["index01"] if i + 1 < len(tracks) else total_sectors
            bf.seek(start * SECTOR_SIZE)
            pcm = bf.read((end - start) * SECTOR_SIZE)
            out_wav = os.path.join(out_dir, f"track{tr['num']:02d}.wav")
            write_wav(out_wav, pcm)
            dur = (end - start) / FRAMES_PER_SEC
            print(f"Track {tr['num']:02d}: {dur:.1f}s -> {out_wav}")


if __name__ == "__main__":
    main()
