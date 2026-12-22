#!/usr/bin/env python3
"""Runs the VICE test programs that apply to this emulator and reports what passes.

usage: testbench.py RUNNER ROM_DIRECTORY TESTPROGS_DIRECTORY [--only REGEX] [--out FILE]

TESTPROGS_DIRECTORY is a checkout of https://github.com/libsidplayfp/VICE-testprogs. Tests are
read from testbench/c64-testlist.in. Tests that need a G64 or P64 disk, a cartridge, a newer CIA
or VIC-II, or a person to look at them are not run. Screenshot tests compare every pixel with VICE's
reference image.
"""
import argparse, concurrent.futures, os, re, struct, subprocess, tempfile, zlib

SUITES = ("CPU", "CIA", "VICII", "SID", "drive", "interrupts", "general/Lorenz-2.15")
# Options naming hardware or media this emulator does not have.
UNSUPPORTED = ("cia-new", "vicii-new", "vicii-ntscold", "mountd81", "mountg64", "mountp64",
               "mountcrt", "reu", "geo")
# Options asking for the newer sound chip, the 8580; the others run on the 6581.
NEW_SID = ("sid-new", "sid-8580", "new-sid")
BOOT = 3000000
# The core's default palette, which is also the one VICE's reference images were made with.
PALETTE = [bytes.fromhex(c) for c in (
    "000000 ffffff 68372b 70a4b2 6f3d86 588d43 352879 b8c76f "
    "6f4f25 433900 9a6759 444444 6c6c6c 9ad284 6c5eb5 959595").split()]


def tests(root, only):
    seen = set()
    for line in open(os.path.join(root, "testbench", "c64-testlist.in")):
        line = line.strip()
        if not line or line.startswith("#"):
            continue
        fields = line.split(",")
        if len(fields) < 4:
            continue
        directory, program, kind, cycles = fields[:4]
        options = [o.split(":")[0] for o in fields[4:]]
        disk = next((o.split(":", 1)[1] for o in fields[4:] if o.startswith("mountd64:")), None)
        directory = os.path.normpath(os.path.join("testbench", directory))
        suite = next((s for s in SUITES if directory == s or directory.startswith(s + "/")), None)
        if suite is None or kind not in ("exitcode", "screenshot"):
            continue
        if any(o.startswith(UNSUPPORTED) for o in options):
            continue
        name = os.path.join(directory, program)
        if (name, kind, disk) in seen or (only and not re.search(only, name)):
            continue
        seen.add((name, kind, disk))
        expected = {"expect:error": 1, "expect:timeout": 2}
        expected_status = next((expected[o] for o in fields[4:] if o in expected), 0)
        new_sid = any(o.startswith(NEW_SID) for o in options)
        if disk:
            disk = os.path.join(directory, disk)
        yield suite, name, disk, kind, int(cycles), "vicii-ntsc" in options, new_sid, expected_status


def read_bmp(path):
    data = open(path, "rb").read()
    width, height = struct.unpack("<ii", data[18:26])
    pixels = data[54:]
    return width, abs(height), [pixels[i:i + 3][::-1] for i in range(0, len(pixels), 4)]


def read_png(path):
    data = open(path, "rb").read()
    offset, idat, palette = 8, b"", None
    while offset < len(data):
        length, tag = struct.unpack(">I4s", data[offset:offset + 8])
        body = data[offset + 8:offset + 8 + length]
        if tag == b"IHDR":
            width, height, depth, color = struct.unpack(">IIBB", body[:10])
        elif tag == b"PLTE":
            palette = [body[i:i + 3] for i in range(0, length, 3)]
        elif tag == b"IDAT":
            idat += body
        offset += 12 + length
    channels = {0: 1, 2: 3, 3: 1, 4: 2, 6: 4}[color]
    stride = (width * channels * depth + 7) // 8
    step = max(1, channels * depth // 8)
    raw, previous, rows = zlib.decompress(idat), bytearray(stride), []
    for y in range(height):
        kind = raw[y * (stride + 1)]
        row = bytearray(raw[y * (stride + 1) + 1:(y + 1) * (stride + 1)])
        for i in range(stride):
            left = row[i - step] if i >= step else 0
            up = previous[i]
            corner = previous[i - step] if i >= step else 0
            if kind == 1:
                row[i] = (row[i] + left) & 255
            elif kind == 2:
                row[i] = (row[i] + up) & 255
            elif kind == 3:
                row[i] = (row[i] + (left + up) // 2) & 255
            elif kind == 4:
                p = left + up - corner
                nearest = min((abs(p - left), 0, left), (abs(p - up), 1, up),
                              (abs(p - corner), 2, corner))[2]
                row[i] = (row[i] + nearest) & 255
        rows.append(row)
        previous = row
    pixels = []
    for row in rows:
        if color == 3:
            for x in range(width):
                index = (row[x * depth // 8] >> (8 - depth - x * depth % 8)) & ((1 << depth) - 1)
                pixels.append(palette[index])
        else:
            pixels.extend(bytes(row[x * step:x * step + 3]) for x in range(width))
    return width, height, pixels


def run(args, test):
    suite, name, disk, kind, cycles, ntsc, new_sid, expected_status = test
    path = os.path.join(args.testprogs, name)
    if not os.path.isfile(path):
        return test, "missing", None
    command = [args.runner, args.roms, path, str(cycles + BOOT)]
    if ntsc:
        command.append("--ntsc")
    if new_sid:
        command.append("--8580")
    if suite == "drive":
        command.append("--drive")
    if disk:
        command += ["--disk", os.path.join(args.testprogs, disk)]
    image = None
    if kind == "screenshot":
        base, leaf = os.path.split(path)
        for folder in ("references", "reference"):
            candidate = os.path.join(base, folder, leaf + ".png")
            if os.path.isfile(candidate):
                image = candidate
                break
        if image is None:
            return test, "no reference", None
        handle, shot = tempfile.mkstemp(suffix=".bmp")
        os.close(handle)
        command += ["--bmp", shot]
    status = subprocess.run(command, capture_output=True).returncode
    if kind == "exitcode":
        passed = status == expected_status
        return test, "pass" if passed else {1: "fail", 2: "timeout", 3: "error"}.get(status, "fail"), None
    try:
        ours, theirs = read_bmp(shot), read_png(image)
    except Exception:
        return test, "error", None
    finally:
        os.unlink(shot)
    return test, None, (ours, theirs)


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("runner")
    parser.add_argument("roms")
    parser.add_argument("testprogs")
    parser.add_argument("--only")
    parser.add_argument("--out")
    args = parser.parse_args()

    selected = list(tests(args.testprogs, args.only))
    with concurrent.futures.ProcessPoolExecutor() as pool:
        results = list(pool.map(run, [args] * len(selected), selected))

    final = []
    for test, verdict, pair in results:
        detail = ""
        if pair:
            ours, theirs = pair
            if ours[:2] != theirs[:2]:
                verdict, detail = "size differs", f"{theirs[0]}x{theirs[1]}"
            else:
                nearest = {c: min(PALETTE, key=lambda p: sum((x - y) ** 2 for x, y in zip(p, c)))
                           for c in set(theirs[2])}
                wrong = sum(nearest[o] != m for m, o in zip(ours[2], theirs[2]))
                verdict = "pass" if wrong == 0 else "fail"
                detail = "" if wrong == 0 else f"{wrong} pixels"
        suite, name, disk, kind = test[:4]
        if disk:
            name = f"{name} [{os.path.basename(disk)}]"
        final.append((suite, name, kind, verdict, detail))

    summary = {}
    for suite, name, kind, verdict, detail in final:
        key = (suite, kind)
        passed, total = summary.get(key, (0, 0))
        summary[key] = (passed + (verdict == "pass"), total + 1)
    if args.out:
        with open(args.out, "w") as out:
            for row in sorted(final):
                out.write("\t".join(row) + "\n")
    for (suite, kind), (passed, total) in sorted(summary.items()):
        print(f"{suite:22} {kind:11} {passed:4} / {total}")
    print(f"{'total':34} {sum(p for p, _ in summary.values()):4} / {len(final)}")


if __name__ == "__main__":
    main()
