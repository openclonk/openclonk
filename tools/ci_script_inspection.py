#!/usr/bin/env python3
"""Exercise live script inspection against linked content and a scenario override."""

import argparse
import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import time

CTL = Path(__file__).with_name("oc_ctl.py")
PROBE = """#appendto Rock
protected func Hit(x, y) { return _inherited(x, y, ...); }
local ActMap = {
    Probe = { Delay = 1, StartCall = "Hit", PhaseCall = "MissingHook", EndCall = "~OptionalHook" },
    Transition = { StartCall = "MissingHook", EndCall = "MissingHook", AbortCall = "MissingHook" },
    Inactive = { Delay = 0, PhaseCall = "UnusedHook" }
};
"""


def run(build, root, mode):
    session = str(root / "session")

    def ctl(*args, expected=0, stdin=None):
        result = subprocess.run([sys.executable, CTL, "--session", session, *args],
                                stdin=stdin, capture_output=True, text=True, timeout=60)
        if result.returncode != expected:
            raise RuntimeError(f"{args} returned {result.returncode}\n{result.stdout}\n{result.stderr}")
        return json.loads(result.stdout)

    scenario = root / "Inspection.ocs"
    system = scenario / "System.ocg"
    system.mkdir(parents=True)
    config = scenario / "Scenario.txt"
    settings = "[Head]\nTitle=Inspection\nNoInitialize=true\n[Definitions]\nDefinition1=Objects.ocd\n"
    config.write_text(settings + "SkipDefs=InspectionSkipped=1\n", encoding="utf-8")
    probes = scenario / "Probes.ocd"
    probes.mkdir()
    (probes / "Title.txt").write_text("US:Probe Group\n", encoding="utf-8")
    for name in ("InspectionLoaded", "InspectionSkipped", "InspectionHidden"):
        directory = probes / (name + ".ocd")
        directory.mkdir(parents=True)
        visibility = "HideInCreator=true\n" if name == "InspectionHidden" else ""
        (directory / "DefCore.txt").write_text(
            f"[DefCore]\nid={name}\nVersion=8,0\nCategory=C4D_StaticBack\n{visibility}", encoding="utf-8")
        (directory / "Script.c").write_text("func BeforeReload() {}\n", encoding="utf-8")
    loaded = probes / "InspectionLoaded.ocd" / "Script.c"
    probe = system / "Probe.c"
    probe.write_text(PROBE, encoding="utf-8")
    (system / "Search.c").write_text("""
        global func RemoveEarlierMatch(array seen)
        {
            if (seen[0]) seen[0]->RemoveObject();
            else seen[0] = this;
            return true;
        }

        global func EqualSearchKey() { return 1; }

        global func RemoveOtherMatch(array pair)
        {
            for (var item in pair)
                if (item && item != this) item->RemoveObject();
            return 1;
        }
    """, encoding="utf-8")
    # POSIX servers quit on stdin EOF. Keep the writer alive until the socket
    # session ends even when the CI runner itself reads from /dev/null.
    reader, writer = os.pipe()
    try:
        ctl("start", "--mode", mode, "--paused", "--build", build, "--seed", "1", scenario, stdin=reader)
        assert not ctl("script-info", "InspectionSkipped", expected=1)["ok"]
        raw = ctl("defs", "--all", "Inspection")
        assert {d["id"] for d in raw["defs"]} == {"InspectionLoaded", "InspectionHidden"}, raw
        assert all("group" not in d for d in raw["defs"])
        visible = ctl("defs", "--creator", "Inspection")
        assert [(d["id"], d["group"]) for d in visible["defs"]] == [("InspectionLoaded", "Probe Group")], visible
        assert ctl("script-info", "InspectionLoaded", "--callback", "BeforeReload")["implementations"]
        loaded.write_text("func AfterReload() {}\n", encoding="utf-8")
        ctl("reload", "InspectionLoaded", "--kind", "def")
        assert not ctl("script-info", "InspectionLoaded", "--callback", "BeforeReload")["implementations"]
        assert ctl("script-info", "InspectionLoaded", "--callback", "AfterReload")["implementations"]
        assert "Clonk" in ctl("script-info", "Clonk_Generic")["dependents"]
        info = ctl("script-info", "Clonk", "--callback", "CheckStuck")
        assert any(s["role"] == "include" and s["path"] == info["implementations"][0]["path"]
                   for s in info["sources"])
        rock = ctl("script-info", "Rock", "--callback", "Hit")
        assert [s["role"] for s in rock["sources"]] == ["self", "append"], rock
        active, inherited = rock["implementations"]
        assert active["path"].endswith("Probe.c") and active["line"] == 2, active
        assert inherited["path"] == rock["sources"][0]["path"] and inherited["line"] > 0
        assert not ctl("script-info", "Rock", "--callback", "MissingHook")["implementations"]
        assert not ctl("check-actions", "UnknownProbeDef", expected=1)["ok"]
        report = ctl("check-actions", expected=1)
        assert report["missing"] == [
            {"definition": "Rock", "action": action, "property": prop, "callback": "MissingHook"}
            for action, prop in [("Probe", "PhaseCall"), ("Transition", "StartCall"),
                                 ("Transition", "EndCall"), ("Transition", "AbortCall")]
        ], report
        assert ctl("check-actions", "Rock", expected=1)["checked"] == 5
        config.write_text(settings, encoding="utf-8")
        probe.write_text(PROBE.replace("MissingHook", "Hit"), encoding="utf-8")
        ctl("reload", "--kind", "scenario", "--paused")
        assert ctl("script-info", "InspectionSkipped", "--callback", "BeforeReload")["implementations"]
        assert ctl("script-info", "InspectionLoaded", "--callback", "AfterReload")["implementations"]
        visible = ctl("defs", "--creator", "Inspection", "--limit", "1")
        assert visible["total"] == 2 and len(visible["defs"]) == 1, visible
        # A later predicate or sort callback can invalidate a previous match,
        # or a match whose sort key has not yet been evaluated.
        for query in (
            'FindObject(in_pair, Find_Func("RemoveEarlierMatch", []), Sort_Func("EqualSearchKey"))',
            'FindObject(in_pair, Sort_Func("RemoveOtherMatch", pair))',
            'FindObjects(in_pair, Find_Func("RemoveEarlierMatch", []))',
            'FindObjects(in_pair, Sort_Multiple(Sort_Func("RemoveOtherMatch", pair), Sort_Mass()))',
        ):
            code = """
                var pair = [CreateObject(Rock, 50, 50), CreateObject(Rock, 60, 50)];
                var in_pair = Find_InArray(pair);
                var result = QUERY;
                var live = FindObjects(in_pair);
                if (GetLength(live) != 1) return false;
                if (GetType(result) == C4V_Array)
                    return GetLength(result) == 1 && result[0] == live[0];
                return result == live[0];
            """.replace("QUERY", query)
            assert ctl("eval", code)["value"], query
        # Missing definitions must leave existing landscape collision masks intact.
        mask = """
            ClearFreeRect(70, 70, 60, 60);
            if (GBackSolid(97, 98)) return false;
            CreateObject(MovingBrick, 100, 100);
            return GBackSolid(97, 98);
        """
        assert ctl("eval", mask)["value"]
        assert not ctl("reload", "MissingInspectionDef", "--kind", "def", expected=1)["ok"]
        assert ctl("eval", "GBackSolid(97, 98)")["value"], "failed reload removed a live mask"
        # A live mesh must keep its material when its definition is replaced in place.
        number = ctl("eval", "CreateObject(Lorry, 100, 100)->ObjectNumber()")["value"]
        material_query = f"Object({number})->GetMeshMaterial(0)"
        # Check the initial scenario reload too. Reusing an old material address
        # could silently swap Lorry and Lorry_Damaged on any reload.
        for attempt in range(6):
            if attempt:
                ctl("reload", "Lorry", "--kind", "def")
            material = ctl("eval", material_query)["value"]
            assert material == "Lorry", (attempt, material)
        # A target window survives passive deactivation. Clearing references or
        # removing the target closes only that window, before the next frame.
        lifecycle = """
            var target = CreateObject(Rock, 100, 100);
            var menu = GuiOpen({Target = target, Symbol = target});
            var other = GuiOpen({Symbol = target});
            if (!menu || !other) return false;
            target->Message("Removal probe");
            target->SetLightRange(20, 10);
            if (!target->CreateParticle("Smoke", 0, 0, 0, 0, 20, {Attach = ATTACH_Front}, 1)) return false;
            if (!target->CreateParticle("Smoke", 0, 0, 0, 0, 20, {Attach = ATTACH_Back}, 1)) return false;
            target->SetObjectStatus(C4OS_INACTIVE, false);
            if (!GuiUpdate({Text = "Retained"}, menu)) return false;
            target->SetObjectStatus(C4OS_NORMAL);
            target->SetObjectStatus(C4OS_INACTIVE, true);
            if (GuiClose(menu)) return false;
            target->SetObjectStatus(C4OS_NORMAL);
            menu = GuiOpen({Target = target});
            if (!menu) return false;
            target->Message("Reactivated");
            if (!target->CreateParticle("Smoke", 0, 0, 0, 0, 20, {Attach = ATTACH_Back}, 1)) return false;
            target->RemoveObject();
            return !GuiClose(menu) && GuiClose(other);
        """
        result = ctl("eval", " ".join(lifecycle.split()))
        assert result["value"] is True, result
        clean = ctl("check-actions")
        assert clean["checked"] == report["checked"] and not clean["missing"], clean
        print(f"Script inspection and object cleanup passed with {clean['checked']} linked action callbacks after reload.")
    finally:
        try:
            ctl("stop")
        finally:
            os.close(reader)
            os.close(writer)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("build", type=Path)
    parser.add_argument("--mode", choices=("headless", "hidden"), default="headless")
    args = parser.parse_args()
    directory = tempfile.TemporaryDirectory(prefix="oc-inspect-")
    try:
        run(args.build.resolve(), Path(directory.name), args.mode)
    finally:
        # Windows can briefly retain file handles after the graphical client exits.
        deadline = time.monotonic() + 5
        while True:
            try:
                directory.cleanup()
                break
            except PermissionError:
                if time.monotonic() >= deadline:
                    raise
                time.sleep(0.1)
