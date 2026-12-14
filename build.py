"""Build DOOM into a single self-contained HTML file.

    python build.py              -> dist/doom.html (load a WAD in the page)
    python build.py doom1.wad    -> also dist/doom1.html with the WAD inside

Needs the Zig toolchain (pip install ziglang) for clang + wasm-ld.
wasm-opt (binaryen) and the zopfli module are used when present.
"""
import base64, glob, os, re, shutil, subprocess, sys, zlib

ROOT = os.path.dirname(os.path.abspath(__file__))
SRC, OUT, BUILD = (os.path.join(ROOT, d) for d in ("src", "dist", "build"))
WASM = os.path.join(BUILD, "doom.wasm")

CFLAGS = [
    "-target", "wasm32-freestanding", "-Oz", "-std=gnu89", "-w",
    "-nostdinc", "-I" + os.path.join(SRC, "libc"), "-DNORMALUNIX",
    "-fno-strict-aliasing", "-fwrapv", "-fno-stack-protector",
    "-mbulk-memory", "-msign-ext", "-mnontrapping-fptoint", "-mmutable-globals",
    "-ffunction-sections", "-fdata-sections",
]
LDFLAGS = [
    "--no-entry", "--gc-sections", "--stack-first", "-z", "stack-size=1048576",
    "--strip-all", "--allow-undefined-file=" + os.path.join(ROOT, "web", "imports.txt"),
]
ZIG = [sys.executable, "-m", "ziglang"]


def run(cmd):
    print(" ".join(cmd[:6]), "..." if len(cmd) > 6 else "")
    subprocess.run(cmd, check=True)


def compile_wasm():
    from concurrent.futures import ThreadPoolExecutor
    os.makedirs(BUILD, exist_ok=True)
    srcs = sorted(glob.glob(os.path.join(SRC, "*.c"))) + [os.path.join(SRC, "libc", "libc.c")]
    objs = [os.path.join(BUILD, os.path.basename(f)[:-2] + ".o") for f in srcs]
    print(f"compiling {len(srcs)} files")
    with ThreadPoolExecutor(os.cpu_count()) as pool:
        for r in pool.map(lambda so: subprocess.run([*ZIG, "cc", *CFLAGS, "-c", so[0], "-o", so[1]],
                                                    capture_output=True, text=True), zip(srcs, objs)):
            if r.returncode:
                sys.exit(r.stdout + r.stderr)
    run([*ZIG, "wasm-ld", *LDFLAGS, *objs, "-o", WASM])
    opt = shutil.which("wasm-opt")
    if opt:
        run([opt, "-Oz", "--strip-debug", "--strip-producers", "--enable-bulk-memory",
             "--enable-sign-ext", "--enable-nontrapping-float-to-int", "--enable-mutable-globals",
             WASM, "-o", WASM])
    return open(WASM, "rb").read()


def deflate(data):
    try:
        import zopfli.zlib as zz  # ~5% smaller, same format
        raw = zz.compress(data)[2:-4]
    except ImportError:
        c = zlib.compressobj(9, zlib.DEFLATED, -15, 9)
        raw = c.compress(data) + c.flush()
    return base64.b64encode(raw).decode()


def minify(html):
    # The shell is written to survive this: comments only on their own lines.
    lines = (l.strip() for l in html.splitlines())
    return "\n".join(l for l in lines if l and not l.startswith("//"))


def main():
    wasm = compile_wasm()
    shell = minify(open(os.path.join(ROOT, "web", "shell.html"), encoding="utf-8").read())
    wasm64 = deflate(wasm)
    os.makedirs(OUT, exist_ok=True)
    targets = [("doom.html", "")]
    for wad in sys.argv[1:2]:
        name = os.path.splitext(os.path.basename(wad))[0].lower() + ".html"
        targets.append((name, deflate(open(wad, "rb").read())))
    for name, wad64 in targets:
        page = shell.replace("%WASM%", wasm64, 1).replace("%WAD%", wad64, 1)
        path = os.path.join(OUT, name)
        open(path, "w", encoding="utf-8", newline="\n").write(page)
        print(f"{path}: {len(page):,} bytes (wasm {len(wasm):,} -> {len(wasm64):,} as base64)")


if __name__ == "__main__":
    main()
