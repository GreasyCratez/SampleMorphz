"""Full standalone build and verification pipeline for GreasyCratez SampleMorphz.

    python tools/build_all.py 

Order: parameter contract -> programs -> sample analysis -> DSP probe -> native build (params.json) -> skin over the baked plates ->
logo check -> tile and icon -> full SDK build (native + arm32 + arm64 + validator) -> host_sim -> preset_report_check
-> preview_ui -> package zip. The plates (render_plates.py) and the samples (make_content.py) are made separately.
"""
import json
import os
import shutil
import subprocess
import sys
import zipfile
from pathlib import Path

root = Path(__file__).resolve().parents[1]
os.chdir(root)
sdk = Path(os.environ.get("MPC_SDK", root.parents[1])).resolve()
hand = Path(os.environ.get("GC_HANDBOOK", sdk / "plugins/GreasyCratez-Handbook"))
py = sys.executable


def run(*args, log=None, env=None):
    print(">", *args, flush=True)
    r = subprocess.run(args, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, env=env)
    text = r.stdout.decode(errors="replace")
    print(text, flush=True)
    if log:
        Path("build/" + log).write_text(text, encoding="utf-8")
    r.check_returncode()
    return text


def main():
    ext = ".exe" if os.name == "nt" else ""
    dll = "build/native/samplemorphz." + ("dll" if ext else "dylib" if sys.platform == "darwin" else "so")
    sim = sdk / ".sdk-tools" / ("host_sim" + ext)
    report = sdk / ".sdk-tools" / ("preset_report_check" + ext)
    Path("build").mkdir(exist_ok=True)

    run(py, "tools/panel.py")
    run(py, "tools/bank.py")
    jobs = [subprocess.Popen([py, "tools/build_probe.py", n]) for n in ("probe", "analysis", "pictures")]
    assert not any([j.wait() for j in jobs]), "a test did not compile"
    run(str(root / "build" / ("analysis" + ext)), "Content/Samples", log="analysis.log")
    Path("build/pictures.json").write_text(subprocess.run([str(root / "build" / ("pictures" + ext))], stdout=subprocess.PIPE, check=True).stdout.decode())
    probe = str(root / "build" / ("probe" + ext))
    # the parts do not depend on each other; CPU is timed alone, after them
    parts = [(p, subprocess.Popen([probe, p], stdout=subprocess.PIPE, stderr=subprocess.STDOUT)) for p in ("pitch", "morph", "motion", "state", "bank", "stress")]
    log = ""
    for p, job in parts:
        log += job.communicate()[0].decode(errors="replace")
        assert job.returncode == 0, "probe %s failed:\n%s" % (p, log)
    log += run(probe, "speed")
    Path("build/probe.log").write_text(log, encoding="utf-8")

    shutil.rmtree("skins", ignore_errors=True)
    run(py, str(sdk / "tools/build.py"), str(root), "--target", "native", log="native.log")
    run(py, "tools/make_skin.py", "build/params.json", "skins", "--preview", "docs/skin-preview", log="skin.log")

    if (hand / "tools/logo_check.py").exists():
        run(py, str(hand / "tools/logo_check.py"), str(root))

    run(py, str(sdk / "tools/make_tile.py"), str(root),
        "--background", "build/tile_art.png", "--dim", "0", "--blur", "0",
        "--accent", "ffce261a", "--text-colour", "ff1c1712", "--glow", "0", "--preview", "build/grid.png")

    run(py, str(sdk / "tools/build.py"), str(root), log="sdk.log")
    run(str(sim), dll, "test", "--wav", "build/test.wav", log="host.log")
    if report.exists():
        run(str(report), dll, log="preset.log")
    else:
        print("Preset reporting checker unavailable. Run before release.")

    run(py, str(sdk / "tools/preview_ui.py"), str(root), log="preview.log")
    dest = root / "docs/skin-preview/sdk"
    dest.mkdir(exist_ok=True, parents=True)
    for path in Path("build/preview").glob("TUI*.png"):
        shutil.copy(path, dest)

    run(py, str(sdk / "tools/package.py"), str(root))
    ver = json.loads(Path("plugin.json").read_text(encoding="utf-8"))["version"]
    with zipfile.ZipFile("dist/samplemorphz-%s-mpc.zip" % ver) as z:
        assert z.testzip() is None
        for arch in ("arm32", "arm64"):
            assert any(n.endswith("VST/samplemorphz-%s.so" % arch) for n in z.namelist())
    print("SampleMorphz standalone build and tests complete.")


if __name__ == "__main__":
    main()
