"""Camera back ends from outside this repository, built in by name (docs/xcore.md): those in `tests/backends/`, in programs of their own."""

from __future__ import annotations

import json
import os
import re
import shutil
import signal
import subprocess
import sys
from pathlib import Path

import msgpack
import pytest
from consoles import WHO, Console, videos, wait_for
from pictures import ROOT, program
from sessions import Listener, camera_file

from wl_xgaze import live

DUMMY = ROOT / "tests" / "backends" / "dummy"
BREAKS = ROOT / "tests" / "backends" / "breaks"
TRACK = "xgaze-track"
XCORE = ROOT / "xcore"
RELEASE = XCORE / "cmake" / "no_back_ends.cmake"
JOBS = "3"


def _run(*command, says: int | None = 0, **more) -> subprocess.CompletedProcess:
    done = subprocess.run([str(part) for part in command], capture_output=True, text=True, **more)
    assert says is None or done.returncode == says, done.stdout[-4000:] + done.stderr[-4000:]
    return done


def _cached(name: str) -> str:
    """What this build was configured with."""
    cache = (program(TRACK).parent / "CMakeCache.txt").read_text(encoding="utf-8")
    return re.search(rf"^{name}:\w+=(.*)$", cache, re.M)[1]


# The build that everyone has: no back end from outside ------------------------------------------------------------------------------


def test_the_default_build_has_none():
    done = _run(program(TRACK), "--back-ends")
    assert (done.stdout, done.stderr) == ("none\n", "")
    assert _run(program(TRACK), "--back-ends", "x", says=2).stderr.startswith("xgaze-track --left CAM")


def test_a_release_is_refused_unless_the_program_says_it_has_none(tmp_path):
    def check(*given, says: int) -> str:
        return " ".join(_run("cmake", *given, "-P", RELEASE, says=says).stderr.split())

    check(f"-DPROGRAM={program(TRACK)}", says=0)
    assert "say which program" in check(says=1)
    assert "NOT to be released" in check(f"-DPROGRAM={tmp_path / 'nowhere'}", says=1)
    for text, says in (("echo dummy abc", "has camera back ends from elsewhere built in: NOT to be released dummy abc"), ("exit 2", "does not say which"),
                       (":", "does not say which"), ("echo none; echo dummy abc", "has camera back ends"), ("echo none of your business", "has camera back ends"),
                       ("echo none; exit 1", "does not say which")):
        made = tmp_path / "made"
        made.write_text(f"#!/bin/sh\n{text}\n")
        made.chmod(0o755)
        assert says in check(f"-DPROGRAM={made}", says=1)


def _asked(folder: Path, to: str, left: str, right: str, *more) -> list:
    return ["--left", left, "--right", right, "--settings", folder / "settings.toml", "--to", to, "--clock", "stepped", *more]


@pytest.fixture
def folder(tmp_path) -> Path:
    videos(tmp_path)
    (tmp_path / "settings.toml").write_text(f'camera = "{camera_file(tmp_path, 420, 360, 500.0).name}"\n', encoding="utf-8")
    for side in ("left", "right"):
        (tmp_path / f"{side}.toml").write_text(f'video = "{side}.ximg"\ngain_db = 3\n', encoding="utf-8")
    return tmp_path


@pytest.fixture
def listener():
    made = Listener()
    yield made
    made.close()


def _to(listener: Listener) -> str:
    return f"127.0.0.1:{listener.address[1]}"


def test_a_name_that_is_not_in_the_build_refuses_to_start_and_never_simulates(folder, listener):
    known = f"file:{folder / 'left.ximg'}"
    for left, right in (("absent:17", known), (known, "absent:17"), ("absent", known), ("absent:", known), (f"absent:{folder / 'left.ximg'}", known)):
        # Also with a settings file that is not there: nothing else is looked at first.
        for more in ((), ("--settings", folder / "nowhere.toml")):
            done = _run(program(TRACK), *_asked(folder, _to(listener), left, right, *more), says=1, timeout=60)
            assert done.stderr == "xgaze-track: absent: not in this build. Always there: sim, file, push. Camera back ends built in: none\n"
    assert listener.take() == []


def test_xgaze_run_says_so_too_and_does_not_try_again(folder, listener):
    """Nor does it go on with the other eye's camera alone, as it would without one that cannot be opened."""
    right = f"sim:{folder / 'right.ximg'}"
    done = _run(program("xgaze-run"), "--", *_asked(folder, _to(listener), "absent:17", right, "--control", "127.0.0.1:0"), says=1, timeout=60)
    assert done.stderr.count("started xgaze-track") == 1
    assert "it never began." in done.stderr and "absent: not in this build" in done.stderr.split("it never began.")[1]


@pytest.mark.parametrize("kind", ["sim", "file", "push"])
@pytest.mark.parametrize("side", ["left", "right"])
def test_our_own_cameras_take_no_back_ends_settings(folder, listener, kind, side):
    ours = f"{kind}:{folder / 'left.ximg'}"
    done = _run(program(TRACK), *_asked(folder, _to(listener), ours, ours, f"--{side}-back-end", folder / "left.toml"), says=1, timeout=60)
    assert done.stderr == f"xgaze-track: --{side}-back-end is for a camera NAME:SERIAL, and {ours} is none\n"


# The number of the interface --------------------------------------------------------------------------------------------------------


def _compiled(tmp_path: Path, text: str) -> subprocess.CompletedProcess:
    source = tmp_path / "one.cpp"
    source.write_text(f'#include "xcore/backends.hpp"\n{text}\n', encoding="utf-8")
    return _run(_cached("CMAKE_CXX_COMPILER"), "-std=c++20", "-Wall", "-Wextra", "-Wpedantic", "-Werror", "-fsyntax-only", "-I", ROOT / "xcore" / "include", source, says=None)


def test_a_back_end_written_for_another_interface_does_not_compile(tmp_path):
    body = "{ return asked.serial.empty() ? nullptr : nullptr; }"
    good = _compiled(tmp_path, f"WL_CAMERA_BACK_END(one, 1, asked) {body}")
    assert good.returncode == 0, good.stderr
    for number in (0, 2):
        bad = _compiled(tmp_path, f"WL_CAMERA_BACK_END(one, {number}, asked) {body}")
        assert bad.returncode != 0
        assert f"camera back end one was written for interface {number}, and this is interface 1" in bad.stderr.replace('" "', "")
    # "Whatever it is now" is no statement of what it was written for.
    vague = _compiled(tmp_path, f"WL_CAMERA_BACK_END(one, xcore::kBackEndInterface, asked) {body}")
    assert vague.returncode != 0 and "say the interface it was written for as a plain number" in vague.stderr.replace('" "', "")


# What CMake refuses -----------------------------------------------------------------------------------------------------------------

#: xcore's part of the build alone, with an xcore of one line: quick, where the whole one takes a minute to configure.
ALONE = """\
cmake_minimum_required(VERSION 3.28)
project(alone LANGUAGES CXX)
file(WRITE ${CMAKE_BINARY_DIR}/xcore.cpp "int xcore_is_here() { return 1; }")
add_library(xcore STATIC ${CMAKE_BINARY_DIR}/xcore.cpp)
add_library(xcore::xcore ALIAS xcore)
"""


def _back_end(folder: Path, name: str, cmake: str | None = None) -> Path:
    folder.mkdir()
    (folder / "one.cpp").write_text("int one() { return 1; }\n", encoding="utf-8")
    (folder / "CMakeLists.txt").write_text(cmake or f"add_library(wl_camera_{name} STATIC one.cpp)\n", encoding="utf-8")
    return folder


def _configured(tmp_path: Path, entries: str, says: int | None) -> tuple[str, str]:
    """What CMake said, and the table it wrote."""
    source, build = tmp_path / "alone", tmp_path / "alone-build"
    source.mkdir(exist_ok=True)
    (source / "CMakeLists.txt").write_text(ALONE + f'include("{ROOT / "xcore" / "cmake" / "backends.cmake"}")\n', encoding="utf-8")
    shutil.rmtree(build, ignore_errors=True)
    done = _run("cmake", "-S", source, "-B", build, "-G", "Ninja", f"-DWL_CAMERA_BACKENDS={entries}", says=says)
    table = build / "wl_camera_table.cpp"
    return " ".join((done.stdout + done.stderr).split()), table.read_text(encoding="utf-8") if table.is_file() else ""


@pytest.mark.long
def test_what_cannot_be_built_in_is_refused_by_name(tmp_path):
    one = _back_end(tmp_path / "one", "one")
    empty = tmp_path / "empty"
    empty.mkdir()
    other = _back_end(tmp_path / "other", "other")
    interface = _back_end(tmp_path / "interface", "interface", "add_library(wl_camera_interface INTERFACE)\n")
    shared = _back_end(tmp_path / "shared", "shared", "add_library(wl_camera_shared SHARED one.cpp)\n")
    takes = _back_end(tmp_path / "takes", "takes", "add_library(wl_camera_takes STATIC one.cpp)\nadd_library(wl_camera_other STATIC one.cpp)\n")
    for entries, entry, why in (
        ("one", "one", "not NAME=FOLDER"),
        ("one=", "one=", "not NAME=FOLDER"),
        (f"={one}", f"={one}", "not NAME=FOLDER"),
        (f"one={one};;other={other}", "", "not NAME=FOLDER"),
        (f"One={one}", f"One={one}", "a name is a small letter"),
        (f"1one={one}", f"1one={one}", "a name is a small letter"),
        (f"on-e={one}", f"on-e={one}", "a name is a small letter"),
        (f"one ={one}", f"one ={one}", "a name is a small letter"),
        (f"sim={one}", f"sim={one}", "the name sim is taken"),
        (f"file={one}", f"file={one}", "the name file is taken"),
        (f"push={one}", f"push={one}", "the name push is taken"),
        (f"none={one}", f"none={one}", "the name none is taken"),
        (f"one={one};other={other};one={other}", f"one={other}", "one is there twice"),
        (f"one={tmp_path / 'nowhere'}", f"one={tmp_path / 'nowhere'}", "no such folder"),
        (f"one={one / 'one.cpp'}", f"one={one / 'one.cpp'}", "no such folder"),
        (f"one={empty}", f"one={empty}", "no CMakeLists.txt in that folder"),
        (f"one={one};two={other}", f"two={other}", "that folder makes no static library wl_camera_two"),
        (f"interface={interface}", f"interface={interface}", "that folder makes no static library wl_camera_interface"),
        (f"shared={shared}", f"shared={shared}", "that folder makes no static library wl_camera_shared"),
        (f"takes={takes};other={other}", f"other={other}", "wl_camera_other is there already, from somewhere else"),
    ):
        said, table = _configured(tmp_path, entries, says=1)
        assert f'WL_CAMERA_BACKENDS: "{entry}": {why}'.replace(" ", "") in said.replace(" ", ""), said
        assert table == ""


def _git(folder: Path, *command) -> str:
    return _run("git", "-c", "user.name=a", "-c", "user.email=none", "-c", "commit.gpgsign=false", *command, cwd=folder).stdout.strip()


@pytest.mark.long
def test_the_commit_of_each_is_found_at_every_build(tmp_path):
    """Configured once. What the program then says is tried with a real one: `test_a_program_that_has_xcore_alone_takes_them_too`."""
    one = _back_end(tmp_path / "one", "one")
    two = _back_end(tmp_path / "two", "two")
    _, table = _configured(tmp_path, f"one={one};two=../two", says=0)  # a relative folder is from the top CMakeLists.txt
    assert re.findall(r'\{"(\w+)", WL_CAMERA_COMMIT_(\w+), &wl_camera_(\w+)\}', table) == [("one", "one", "one"), ("two", "two", "two")]
    commits = tmp_path / "alone-build" / "wl_camera_commits.inc"

    def said(**env) -> dict[str, str]:
        _run("cmake", "--build", tmp_path / "alone-build", "--target", "wl_camera_commits", env={**os.environ, **env})
        return dict(re.findall(r'^#define WL_CAMERA_COMMIT_(\w+) "(.*)"$', commits.read_text(encoding="utf-8"), re.M))

    assert said() == {"one": "not a checkout", "two": "not a checkout"}
    _git(one, "init", "-q")
    assert said()["one"] == "not a checkout", "no commit yet"
    _git(one, "add", ".")
    _git(one, "commit", "-q", "-m", "one")
    commit = _git(one, "rev-parse", "HEAD")
    assert re.fullmatch("[0-9a-f]{40}", commit) and said() == {"one": commit, "two": "not a checkout"}
    written = commits.stat().st_mtime_ns
    assert said()["one"] == commit and commits.stat().st_mtime_ns == written, "written again for nothing, and so built again"
    # Whatever this person's git is told to leave out, and whatever repository a hook that builds is running for.
    _git(one, "config", "status.showUntrackedFiles", "no")
    (one / "new.cpp").write_text("int two();\n", encoding="utf-8")
    assert said()["one"] == f"{commit}-dirty"
    (one / "new.cpp").unlink()
    assert said()["one"] == commit
    _git(two, "init", "-q")
    _git(two, "add", ".")
    _git(two, "commit", "-q", "-m", "two")
    other = _git(two, "rev-parse", "HEAD")
    for hook in ({"GIT_DIR": str(two / ".git")}, {"GIT_DIR": str(two / ".git"), "GIT_WORK_TREE": str(two)}, {"GIT_INDEX_FILE": str(tmp_path / "no-index")}):
        assert said(**hook) == {"one": commit, "two": other}, hook
    shutil.rmtree(two / ".git")
    (one / "one.cpp").write_text("int one() { return 2; }\n", encoding="utf-8")
    assert said()["one"] == f"{commit}-dirty"
    _git(one, "commit", "-q", "-a", "-m", "changed")
    assert said()["one"] == _git(one, "rev-parse", "HEAD") != commit
    # A folder that lies in a checkout which does not hold it has no commit there.
    (one / ".gitignore").write_text("two/\n", encoding="utf-8")
    _git(one, "add", ".")
    _git(one, "commit", "-q", "-m", "ignores two")
    two = two.rename(one / "two")
    (tmp_path / "two").symlink_to(two)
    assert said() == {"one": _git(one, "rev-parse", "HEAD"), "two": "not a checkout"}


# The dummy, built in ----------------------------------------------------------------------------------------------------------------


def _fetched() -> list[str]:
    """What the build that runs these tests has fetched, by hash, is not fetched again."""
    return [f"-DFETCHCONTENT_SOURCE_DIR_{name.upper()}={path}" for name in ("tomlplusplus", "nlohmann_json", "libzmq", "cppzmq", "zstd", "blake3")
            if (path := program(TRACK).parent.resolve() / "_deps" / f"{name}-src").is_dir()]


@pytest.fixture(scope="module")
def built(tmp_path_factory) -> tuple[Path, str]:
    """A build of the tracker with three back ends: the dummy, a copy of it by another name in a checkout of its own, and the one that breaks. And the second's commit."""
    folder = tmp_path_factory.mktemp("built")
    second = folder / "second"
    second.mkdir()
    for name in ("CMakeLists.txt", "dummy.cpp"):
        (second / name).write_text((DUMMY / name).read_text(encoding="utf-8").replace("dummy", "second").replace("second.cpp", "dummy.cpp"), encoding="utf-8")
    _git(second, "init", "-q")
    _git(second, "add", ".")
    _git(second, "commit", "-q", "-m", "a second one")
    build = folder / "build"
    _run("cmake", "-S", ROOT, "-B", build, "-G", "Ninja", "-DBUILD_TESTING=OFF", f"-DCMAKE_CXX_COMPILER={_cached('CMAKE_CXX_COMPILER')}",
         f"-DWL_CAMERA_BACKENDS=dummy={DUMMY.relative_to(ROOT)};second={second};breaks={BREAKS}", *_fetched())
    _run("cmake", "--build", build, "--parallel", JOBS, "--target", "xgaze_track", "xgaze_run")
    return build, _git(second, "rev-parse", "HEAD")


@pytest.mark.long
def test_both_are_in_the_program_and_no_release_may_have_them(built):
    build, commit = built
    first, second, _ = _run(build / TRACK, "--back-ends").stdout.splitlines()
    assert re.fullmatch(r"dummy ([0-9a-f]{40}(-dirty)?|not a checkout)", first)
    assert second == f"second {commit}"
    done = _run("cmake", f"-DPROGRAM={build / TRACK}", "-P", RELEASE, says=1)
    assert "NOT to be released" in done.stderr and f"second {commit}" in done.stderr


@pytest.mark.long
def test_their_images_give_the_samples_the_same_images_give_from_a_file(built, folder, listener):
    """End to end, in step, and recorded: two back ends at once, and the recording says what read each camera."""
    build, commit = built

    def samples(left: str, right: str, *more) -> tuple[list[str], str]:
        done = _run(build / TRACK, *_asked(folder, _to(listener), left, right, *more), timeout=120)
        got: list[live.Message] = []
        wait_for(lambda: got.extend(listener.take()) or len(got) == 24)
        return [repr(m.samples) for m in got], done.stderr

    (folder / "storage").mkdir()
    (folder / "one").mkdir()
    of_files, _ = samples(f"file:{folder / 'left.ximg'}", f"file:{folder / 'right.ximg'}")
    of_dummies, said = samples("dummy:17", "second:SN-18", "--left-back-end", folder / "left.toml", "--right-back-end", folder / "right.toml",
                               "--record", folder / "one" / "xeyes", "--storage", f"eyes={folder / 'storage'}", "--under", "one")
    assert of_dummies == of_files and len(set(of_files)) == 24
    assert "xgaze-track: camera back end built in: dummy, " in said and f"xgaze-track: camera back end built in: second, {commit}\n" in said
    [written] = (folder / "one" / "xeyes").glob("*/live.json")
    eyes = json.loads(written.read_text(encoding="utf-8"))["eyes"]
    left, right = eyes["left"]["camera_read"], eyes["right"]["camera_read"]
    assert re.fullmatch(r"from the dummy \(back end dummy, .+\)", left["read"])
    assert right["read"] == f"from the second (back end second, {commit})"
    assert (left["serial"], right["serial"], left["gain_db"]) == ("17", "SN-18", 3)


@pytest.mark.long
def test_a_settings_file_it_cannot_use_is_refused_by_name(built, folder, listener):
    build, _ = built
    good = f"file:{folder / 'right.ximg'}"
    for text, says in (('video = "left.ximg"\n', "bad.toml: missing: gain_db"), ("gain_db = 3\n", "bad.toml: missing: video"),
                       ('video = "left.ximg"\ngain_db = 3\ngain = 3\n', "bad.toml: unknown: gain"), ("video = 3\ngain_db = 3\n", "bad.toml: video is not text"),
                       ('video = "nowhere.ximg"\ngain_db = 3\n', "nowhere.ximg"), ("video\n", "bad.toml: ")):
        (folder / "bad.toml").write_text(text, encoding="utf-8")
        done = _run(build / TRACK, *_asked(folder, _to(listener), "dummy:17", good, "--left-back-end", folder / "bad.toml"), says=1, timeout=60)
        assert says in done.stderr, done.stderr
    for command, says in ((_asked(folder, _to(listener), "dummy:17", good), "dummy:17: it needs a settings file of its own"),
                          (_asked(folder, _to(listener), "dummy:", good), "dummy:: not NAME:SERIAL"),
                          (_asked(folder, _to(listener), "dummy", good), "dummy: not NAME:SERIAL"),
                          (_asked(folder, _to(listener), "dummy:17", "dummy:17", "--left-back-end", folder / "left.toml", "--right-back-end", folder / "right.toml"),
                           "xgaze-track: dummy:17: one camera, and given for both eyes"),
                          (_asked(folder, _to(listener), "third:17", good), "third: not in this build. Always there: sim, file, push. Camera back ends built in: dummy, second, breaks")):
        assert says in _run(build / TRACK, *command, says=1, timeout=60).stderr
    assert listener.take() == []


@pytest.mark.long
def test_the_console_is_told_and_two_trackers_never_have_one_camera(built, folder, monkeypatch):
    """Behind xgaze-run, which passes it all on. The second tracker runs in another folder, where a file has the serial's name."""
    build, commit = built
    monkeypatch.setenv("XGAZE_BUILD", str(build))
    settings = ("--left-back-end", folder / "left.toml", "--right-back-end", folder / "right.toml")
    with Console(folder, *settings, left="dummy:17", right="second:18", run=()) as console:
        facts = console.do("facts")
        assert [one["name"] for one in facts["back_ends"]] == ["dummy", "second", "breaks"]
        assert facts["back_ends"][1] == {"name": "second", "commit": commit} and msgpack.packb(facts["back_ends"])
        assert "own speed" in console.no("speed", who=WHO, rate_hz=1000)
        elsewhere = folder / "elsewhere"
        elsewhere.mkdir()
        (elsewhere / "17").touch()
        with Listener() as one:
            again = _run(build / "xgaze-run", "--", *_asked(folder, _to(one), "dummy:17", "second:19", *settings, "--control", "127.0.0.1:0"),
                         says=1, timeout=60, cwd=elsewhere)
        assert "dummy:17: another tracker has this camera" in again.stderr
        # Another serial number of the same back end is another camera.
        videos(elsewhere)
        with Console(elsewhere, *settings, left="dummy:20", right="second:19", run=()) as other:
            assert other.state()["running"] == "running" and console.state()["running"] == "running"


@pytest.mark.long
@pytest.mark.parametrize("what, words", [("text", "the device is gone"), ("int", "it threw something that is no error, and says nothing")])
@pytest.mark.parametrize("where", ["make", "open", "arm", "report"])
def test_whatever_a_back_end_throws_the_other_eye_goes_on_after_a_restart(built, tmp_path, monkeypatch, where, what, words):
    """The left eye's device goes wrong while the tracker runs, and the tracker is killed: one start again, no more, and the right eye is there."""
    monkeypatch.setenv("XGAZE_BUILD", str(built[0]))
    videos(tmp_path)
    device = tmp_path / "device"
    device.write_text("never\n", encoding="utf-8")
    with Console(tmp_path, "--left-back-end", device, left="breaks:1", right=f"sim:{tmp_path / 'right.ximg'}", run=()) as console:
        wait_for(console.messages)
        device.write_text(f"{where} {what}\n", encoding="utf-8")
        [process] = re.findall(r"started xgaze-track, process (\d+)", "".join(console.said))
        os.kill(int(process), signal.SIGKILL)
        wait_for(lambda: (s := console.state())["restarts"] == 1 and s["running"] == "running")
        console.messages()
        right = []
        wait_for(lambda: right.extend(m.samples[0].right.fine_mark for m in console.messages()) or right.count(live.Mark.GOOD) > 200)
        console.opened()
        assert console.closed()["whole"]
        [written] = (tmp_path / "one" / "xeyes").glob("*/live.json")
        read = json.loads(written.read_text(encoding="utf-8"))["eyes"]["left"]["camera_read"]["read"]
        assert {"make": f"it could not be opened: breaks:1: {words}", "open": f"it could not be opened: example: {words}",
                "arm": "from the one that breaks", "report": f"it could not be read: {words}"}[where] in read
        state = console.state()
        assert (state["restarts"], state["running"]) == (1, "running"), console.said
        assert any("left" in one and "camera" in one for one in state["warnings"]) == (where != "report"), state["warnings"]


@pytest.mark.long
def test_a_program_that_has_xcore_alone_takes_them_too(tmp_path, folder):
    """And one of its back ends needs a maker's own shared library, made elsewhere: that one is in a checkout, and is changed between builds."""
    maker = tmp_path / "maker"
    maker.mkdir()
    (maker / "maker.cpp").write_text('extern "C" int maker_says() { return 42; }\n', encoding="utf-8")
    library = maker / ("libmaker.dylib" if sys.platform == "darwin" else "libmaker.so")
    name = ["-install_name", f"@rpath/{library.name}"] if sys.platform == "darwin" else [f"-Wl,-soname,{library.name}"]
    _run(_cached("CMAKE_CXX_COMPILER"), "-shared", "-fPIC", *name, "-o", library, maker / "maker.cpp")
    linked = _back_end(tmp_path / "linked", "linked", f"""\
add_library(maker SHARED IMPORTED)
set_target_properties(maker PROPERTIES IMPORTED_LOCATION "{library}")
add_library(wl_camera_linked STATIC one.cpp)
target_link_libraries(wl_camera_linked PRIVATE xcore::xcore maker)
""")
    (linked / "one.cpp").write_text("""\
#include "xcore/backends.hpp"
extern "C" int maker_says();
WL_CAMERA_BACK_END(linked, 1, asked) { throw xcore::CameraError(asked.serial + ": the maker says " + std::to_string(maker_says())); }
""", encoding="utf-8")
    _git(linked, "init", "-q")
    _git(linked, "add", ".")
    _git(linked, "commit", "-q", "-m", "linked")
    (tmp_path / "CMakeLists.txt").write_text(
        "cmake_minimum_required(VERSION 3.28)\nproject(consumer LANGUAGES CXX)\nset(CMAKE_CXX_STANDARD 20)\nset(CMAKE_CXX_SCAN_FOR_MODULES OFF)\n"
        f'add_subdirectory("{XCORE}" xcore)\nadd_executable(consumer main.cpp)\ntarget_link_libraries(consumer PRIVATE xcore::backends)\n', encoding="utf-8")
    (tmp_path / "main.cpp").write_text("""\
#include <cstdio>
#include "xcore/backends.hpp"
int main(int, char** given) {
  const xcore::CameraFacts facts = xcore::load_camera(given[1]);
  const auto camera = xcore::back_end_named("dummy").camera({facts, "17", given[2], xcore::real_clock()});
  camera->open();
  std::printf("%s\\n", camera->report().serial->c_str());
  try {
    xcore::back_end_named("linked").camera({facts, "18", "", xcore::real_clock()});
  } catch (const xcore::CameraError& e) {
    std::printf("%s\\n", e.what());
  }
  for (const xcore::BackEnd& one : xcore::back_ends()) std::printf("%s=%s\\n", std::string(one.name).c_str(), std::string(one.version).c_str());
}
""", encoding="utf-8")
    _run("cmake", "-S", tmp_path, "-B", tmp_path / "build", "-G", "Ninja", f"-DCMAKE_CXX_COMPILER={_cached('CMAKE_CXX_COMPILER')}",
         f"-DWL_CAMERA_BACKENDS=dummy={DUMMY};linked={linked}", *_fetched())

    def commit_after_a_build() -> str:
        _run("cmake", "--build", tmp_path / "build", "--parallel", JOBS, "--target", "consumer")
        said = _run(tmp_path / "build" / "consumer", camera_file(folder, 420, 360, 500.0), folder / "left.toml").stdout.splitlines()
        assert said[:2] == ["17", "18: the maker says 42"] and said[2].startswith("dummy=") and len(said) == 4
        return said[3].removeprefix("linked=")

    first = _git(linked, "rev-parse", "HEAD")
    assert commit_after_a_build() == first
    with (linked / "one.cpp").open("a", encoding="utf-8") as file:
        file.write("// changed\n")
    assert commit_after_a_build() == f"{first}-dirty"
    _git(linked, "commit", "-q", "-a", "-m", "changed")
    assert commit_after_a_build() == _git(linked, "rev-parse", "HEAD") != first
