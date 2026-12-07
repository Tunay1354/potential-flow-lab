"""Flowy 2.0 (C++, cpp/) stays in step with 1.x while it is ported (ROADMAP_V2 V2-02, V2-03): the theme copied by
cpp/tools/gen_theme.py is current, cpp/src/app_info.h says the same name as app_info.py, and the golden data of
cpp/tools/make_golden.py are what 1.x computes today."""
import os
import re
import subprocess
import sys

import app_info

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))


def test_theme_data_is_current():
    r = subprocess.run([sys.executable, os.path.join(ROOT, "cpp", "tools", "gen_theme.py"), "--check"],
                       capture_output=True, text=True, cwd=ROOT)
    assert r.returncode == 0, r.stdout + r.stderr


def test_beaver_data_is_current():
    """The beaver's words and the art golden (cpp/tools/gen_beaver_lines.py) are what app/beaver says and draws."""
    r = subprocess.run([sys.executable, os.path.join(ROOT, "cpp", "tools", "gen_beaver_lines.py"), "--check"],
                       capture_output=True, text=True, cwd=ROOT)
    assert r.returncode == 0, r.stdout + r.stderr


def test_app_info_matches():
    with open(os.path.join(ROOT, "cpp", "src", "app_info.h"), encoding="utf-8") as f:
        text = f.read()
    values = dict(re.findall(r'inline constexpr const char \*(\w+) = "([^"]*)";', text))
    for key in ("APP_NAME", "APP_SUBTITLE", "ORGANIZATION", "MASCOT_NAME"):
        assert values[key] == getattr(app_info, key), key
    assert values["APP_VERSION"].startswith("2.")


def test_vscode_workspace_and_run_bat_point_at_the_same_build():
    with open(os.path.join(ROOT, "Flowy.code-workspace"), encoding="utf-8") as f:
        ws = f.read()
    with open(os.path.join(ROOT, "run-flowy2.bat"), "rb") as f:
        bat = f.read()
    with open(os.path.join(ROOT, "cpp", "CMakePresets.json"), encoding="utf-8") as f:
        presets = f.read()
    assert b"\r\n" in bat and b"\n" not in bat.replace(b"\r\n", b"")         # Windows line endings
    assert bat.decode("ascii")                                               # plain letters only (cmd)
    for text in (ws, bat.decode("ascii"), presets):
        assert "C:/flowy-build/windows-dev" in text.replace("\\", "/")
        assert "6.12.1" in text and "msvc2022_64" in text


def test_golden_data_is_current():
    """The C++ tests compare with numbers 1.x computed (cpp/tools/make_golden.py); 1.x must still give exactly those."""
    r = subprocess.run([sys.executable, os.path.join(ROOT, "cpp", "tools", "make_golden.py"), "--check"],
                       capture_output=True, text=True, cwd=ROOT)
    assert r.returncode == 0, r.stdout + r.stderr
