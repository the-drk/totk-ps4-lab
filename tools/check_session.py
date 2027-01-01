#!/usr/bin/env python3
"""Compare two private, manually recorded M10 observation sheets."""
import argparse
import json
from pathlib import Path

if __package__:
    from .check_diagnostic import read_journal, unique_object
else:
    from check_diagnostic import read_journal, unique_object


# Suggested itinerary. Reordering or repeating segments is fine when both
# observers follow the same route and retain all required observations.
ROUTE = {
    "traversal": ("movement", "collisions", "shadows", "water"),
    "settlement": ("npcs", "dialogue"),
    "depths": ("lighting", "shadows"),
    "shrine": ("physics", "progression"),
    "weather": ("lighting", "weather_change"),
    "combat": ("hits", "collisions"),
    "building": ("attachment", "physics"),
    "fusion": ("equipment", "inventory"),
    "inventory": ("items", "menu"),
    "map": ("markers", "menu"),
    "fast_travel": ("transition", "destination"),
    "cutscene": ("video", "dialogue"),
    "save_reload": ("save_integrity", "restored_progress"),
}
DEFECTS = ("major_visual_defect", "invalid_save", "progression_blocker")


def template(role):
    return {"schema": 1, "role": role, "revision": "1.4.3", "run": "", "route": "",
            "segments": [{"scene": scene, "start_s": None, "end_s": None,
                          "checks": dict.fromkeys(checks), "defects": dict.fromkeys(DEFECTS)}
                         for scene, checks in ROUTE.items()]}


def validate(sheet, role):
    if (not isinstance(sheet, dict) or sheet.keys() != template(role).keys()
            or type(sheet["schema"]) is not int or sheet["schema"] != 1
            or sheet["role"] != role or sheet["revision"] != "1.4.3"):
        raise ValueError(f"expected {role} sheet for revision 1.4.3")
    for field in ("run", "route"):
        if not isinstance(sheet[field], str) or not sheet[field].strip():
            raise ValueError(f"missing {role} {field} identifier")
    if not isinstance(sheet["segments"], list):
        raise ValueError("expected segments list")
    seen = set()
    elapsed = 0
    issues = []
    for index, segment in enumerate(sheet["segments"], 1):
        label = f"{role} segment {index}"
        if not isinstance(segment, dict) or segment.keys() != {"scene", "start_s", "end_s", "checks", "defects"}:
            raise ValueError(f"invalid {label}")
        scene = segment["scene"]
        if not isinstance(scene, str) or scene not in ROUTE:
            raise ValueError(f"unknown scene at {label}")
        seen.add(scene)
        start, end = segment["start_s"], segment["end_s"]
        if type(start) is not int or type(end) is not int or start != elapsed or end <= start:
            raise ValueError(f"non-contiguous time at {label}")
        elapsed = end
        for key, required, good in (("checks", ROUTE[scene], True), ("defects", DEFECTS, False)):
            values = segment[key]
            if not isinstance(values, dict) or values.keys() != set(required):
                raise ValueError(f"incorrect {key} at {label}")
            for name, observed in values.items():
                if type(observed) is not bool:
                    raise ValueError(f"unreviewed {name} at {label}")
                if observed != good:
                    issues.append({"role": role, "segment": index, "scene": scene, "issue": name})
    if seen != set(ROUTE):
        raise ValueError("missing scenes " + ", ".join(sorted(set(ROUTE) - seen)))
    return elapsed, issues


def compare(reference, candidate):
    ref_time, ref_issues = validate(reference, "reference")
    duration, issues = validate(candidate, "candidate")
    if reference["run"].strip() == candidate["run"].strip():
        raise ValueError("expected distinct run identifiers")
    if (reference["route"].strip() != candidate["route"].strip() or
            [s["scene"] for s in reference["segments"]] != [s["scene"] for s in candidate["segments"]]):
        raise ValueError("route or scene order differs")
    if duration < 3600:
        issues.append({"role": "candidate", "issue": "under_60_minutes"})
    return {"scope": "manual_observations", "revision": "1.4.3", "candidate_seconds": duration,
            "reference_seconds": ref_time, "segments": len(candidate["segments"]),
            "status": "blocked" if ref_issues or issues else "reviewed",
            "issues": ref_issues + issues}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--template", choices=["reference", "candidate"])
    parser.add_argument("sheets", type=Path, nargs="*")
    args = parser.parse_args()
    if args.template and not args.sheets:
        print(json.dumps(template(args.template), indent=2))
        return 0
    if args.template or len(args.sheets) != 2:
        parser.error("provide --template ROLE or REFERENCE.json CANDIDATE.json")
    try:
        report = compare(*(json.loads(read_journal(path).decode("utf-8"), object_pairs_hook=unique_object)
                           for path in args.sheets))
    except (OSError, ValueError, RecursionError) as exc:
        parser.exit(2, f"Invalid observation sheet: {exc}\n")
    print(json.dumps(report, indent=2))
    return int(report["status"] != "reviewed")


if __name__ == "__main__":
    raise SystemExit(main())
