#!/usr/bin/env python3
"""Audit Brutal+ replays from the SC2 Co-op Native index or replay folders.

Install mpyq and s2protocol, then run:
    python scripts/audit_brutal_plus_mutators.py --db PATH --output build/mutator-audit
    python scripts/audit_brutal_plus_mutators.py --replay-root PATH --output build/mutator-audit

On WSL, use a SQLite backup made on Windows if the live database uses Windows WAL locks.
"""
import argparse
from collections import Counter
from concurrent.futures import ProcessPoolExecutor
from contextlib import closing
import csv
from functools import lru_cache
import hashlib
import importlib.util
import json
import os
from pathlib import Path, PureWindowsPath
import re
import sqlite3

try:
    from mpyq import MPQArchive
    import s2protocol
except ImportError as error:
    raise SystemExit("Install the analysis dependencies with python -m pip install mpyq s2protocol") from error


ROOT = Path(__file__).resolve().parent.parent
PROTOCOL_DIR = Path(s2protocol.__file__).parent / "versions"
BUILDS = sorted(int(path.stem[8:]) for path in PROTOCOL_DIR.glob("protocol[0-9]*.py"))

# Random-roll point ranges and factor limits, as researched from the game.
# https://starcraft2coop.com/resources/brutal
BRACKETS = {
    1: (4, 6, 2, 3),
    2: (7, 8, 2, 3),
    3: (9, 10, 2, 3),
    4: (11, 12, 2, 3),
    5: (15, 16, 2, 4),
    6: (19, 20, 2, 4),
}

ALIASES = {
    "Double Edged": "Double-Edged",
    "Just Die": "Just Die!",
    "Moment Of Silence": "Moment of Silence",
    "Heroes from the Storm (old)": "Heroes from the Storm",
    "Extreme Caution": "Afraid of the Dark",
    "Sharing is Caring": "Sharing Is Caring",
}


def normalize(name):
    return ALIASES.get(name, name)


def game_tables():
    cached = (ROOT / "src/data/cached_mutators.h").read_text(encoding="utf-8")
    match = (ROOT / "src/replay/match_mutators.h").read_text(encoding="utf-8")
    ids = (ROOT / "src/replay/mutator_ids.h").read_text(encoding="utf-8")
    points = {normalize(name): int(cost) for name, cost in
              re.findall(r'\{"([^"]+)",\s*(\d+)\}', cached.split("kMutatorPoints", 1)[1])}
    retry = re.findall(r'"([^"]+)"', match.split("kRetryMutationNames", 1)[1].split("};", 1)[0])

    def names(table):
        section = ids.split(table, 1)[1].split("};", 1)[0]
        return {key: normalize(name) for key, name in re.findall(r'\{"([^"]+)",\s*"([^"]+)"\}', section)}

    return points, retry, names("ids ="), names("kBrutalPlusUnitMarkers"), names("kBrutalPlusUpgradeMarkers")


POINTS, RETRY_NAMES, TRACKER_IDS, UNIT_MARKERS, UPGRADE_MARKERS = game_tables()


@lru_cache(maxsize=None)
def protocol(build):
    # Load protocol modules directly. Older s2protocol loaders import imp, which Python 3.12 removed.
    name = f"protocol{build:05d}"
    spec = importlib.util.spec_from_file_location(name, PROTOCOL_DIR / f"{name}.py")
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


def replay_path(filename, windows_mount):
    path = PureWindowsPath(filename)
    if os.name != "nt" and path.is_absolute() and re.fullmatch(r"[A-Za-z]:", path.drive):
        return Path(windows_mount) / path.drive[0].lower() / Path(*path.parts[1:])
    return Path(filename)


def read_index(database, controls_per_map):
    with closing(sqlite3.connect(database.resolve().as_uri() + "?mode=ro", uri=True)) as db:
        return db.execute("""
            SELECT brutal_plus, map_name, file_path, mutators_json, 'brutal_plus'
            FROM replays WHERE brutal_plus BETWEEN 1 AND 6 AND is_weekly=0
            UNION ALL
            SELECT brutal_plus, map_name, file_path, mutators_json, 'weekly'
            FROM replays WHERE is_weekly=1 AND COALESCE(mutators_json,'[]') NOT IN ('','[]')
            UNION ALL
            SELECT brutal_plus, map_name, file_path, mutators_json, 'normal' FROM (
                SELECT brutal_plus, map_name, file_path, mutators_json,
                       ROW_NUMBER() OVER (PARTITION BY map_name ORDER BY file_mtime DESC, file_path) AS sample
                FROM replays WHERE brutal_plus=0 AND is_weekly=0 AND difficulty='Brutal'
                  AND COALESCE(mutators_json,'[]') IN ('','[]') AND raw_map_name NOT LIKE '[%'
            ) WHERE sample <= ?
        """, (controls_per_map,)).fetchall()


def read_folders(roots, seen):
    paths = {Path(directory) / filename
             for root in roots for directory, _, files in os.walk(root.resolve())
             for filename in files if filename.lower().endswith(".sc2replay")}
    return [(0, "", str(path), "[]", "directory") for path in sorted(paths - seen)]


def track_signals(events):
    units = Counter()
    upgrades = Counter()
    explicit = {}
    for event in events:
        if name := event.get("m_unitTypeName"):
            units[name.decode("utf-8", errors="replace")] += 1
        if name := event.get("m_upgradeTypeName"):
            upgrade = name.decode("utf-8", errors="replace")
            upgrades[upgrade] += 1
            if event.get("m_playerId") == 0 and upgrade.startswith("mutatorinfo"):
                identifier = upgrade.removeprefix("mutatorinfo").lstrip("_")
                explicit[TRACKER_IDS.get(identifier, f"Unknown upgrade {identifier}")] = upgrade

    evidence = {}
    for counts, markers in ((units, UNIT_MARKERS), (upgrades, UPGRADE_MARKERS)):
        for name in sorted(counts.keys() & markers.keys()):
            evidence.setdefault(markers[name], []).append(f"{name} ×{counts[name]}")
    polarity = ("MutatorIsPlayer1", "MutatorIsPlayer2")
    if all(name in upgrades for name in polarity):
        evidence["Polarity"] = [f"{name} ×{upgrades[name]}" for name in polarity]
    return explicit, evidence


def inspect(row, windows_mount):
    tier, map_name, file, indexed_factors, group = row
    report = {"file": file, "map": map_name, "tier": tier, "group": group}
    if group == "directory":
        report["directory_scan"] = True
    try:
        with replay_path(file, windows_mount).open("rb") as handle:
            archive = MPQArchive(handle)
            header_data = archive.header["user_data_header"]["content"]
            build = protocol(BUILDS[-1]).decode_replay_header(header_data)["m_version"]["m_baseBuild"]
            init = archive.read_file("replay.initData")
            if not init:
                raise ValueError("missing replay.initData")
            tracker = None
            failures = []
            for candidate in sorted(BUILDS, key=lambda value: (abs(value - build), value))[:4]:
                parser = protocol(candidate)
                try:
                    lobby = parser.decode_replay_initdata(init)["m_syncLobbyState"]
                    slots = lobby["m_lobbyState"]["m_slots"]
                    actual_tier = max((slot.get("m_brutalPlusDifficulty", 0) for slot in slots), default=0)
                    extension = lobby["m_gameDescription"].get("m_hasExtensionMod", False)
                    if group == "directory":
                        if report["group"] == "brutal_plus" and (actual_tier != tier or extension):
                            raise ValueError("fallback protocol disagrees with the replay difficulty")
                        if actual_tier not in BRACKETS:
                            return {**report, "status": "not_brutal_plus"}
                        if extension:
                            return {**report, "tier": actual_tier, "status": "excluded_extension_mode"}
                        tier = actual_tier
                        report.update(group="brutal_plus", tier=tier)
                    elif group == "brutal_plus" and actual_tier != tier:
                        raise ValueError("difficulty does not match the replay index")
                    if tracker is None:
                        tracker = archive.read_file("replay.tracker.events")
                    if not tracker:
                        raise ValueError("missing replay.tracker.events")
                    tracker_ids, evidence = track_signals(parser.decode_replay_tracker_events(tracker))
                except Exception as error:
                    failures.append(f"{candidate}: {type(error).__name__}: {error}")
                    continue
                break
            else:
                raise ValueError("; ".join(failures))

            if group == "directory":
                metadata = archive.read_file("replay.gamemetadata.json")
                details = parser.decode_replay_details(archive.read_file("replay.details"))
                if not details.get("m_isBlizzardMap", False):
                    return {**report, "group": "directory", "status": "excluded_arcade_map"}
                report["map"] = json.loads(metadata).get("Title", "") if metadata else details["m_title"].decode("utf-8")

        if (group in {"brutal_plus", "normal"} and extension) or (group == "weekly" and not extension):
            return {**report, "status": "excluded_extension_mode"}
        retry_sets = {tuple(sorted(set(idx for idx in slot.get("m_retryMutationIndexes", ()) if idx)))
                      for slot in slots if slot.get("m_brutalPlusDifficulty", 0) == tier and tier}
        retry_sets.discard(())
        if len(retry_sets) > 1:
            raise ValueError("different retry mutation lists in player slots")
        retry_ids = next(iter(retry_sets), ())
        retry_factors = [normalize(RETRY_NAMES[idx - 1]) if 0 < idx <= len(RETRY_NAMES)
                         else f"Unknown retry index {idx}" for idx in retry_ids]
        expected = sorted({normalize(name) for name in json.loads(indexed_factors or "[]")})
        return {
            **report, "status": "read", "build": build, "protocol": candidate,
            "tracker_sha256": hashlib.sha256(tracker).hexdigest(), "retry_factors": retry_factors,
            "tracker_ids": tracker_ids, "evidence": evidence, "expected": expected,
        }
    except Exception as error:
        return {**report, "status": "error", "error": f"{type(error).__name__}: {error}"}


def compare_score(tier, factors, complete):
    min_score, max_score, min_count, max_count = BRACKETS[tier]
    count = len(factors)
    score = sum(POINTS.get(name, 0) for name in factors)
    if count == 0:
        return score, "no_evidence"
    if any(name not in POINTS for name in factors):
        return score, "unscored_factor"
    if min_score <= score <= max_score and min_count <= count <= max_count:
        if complete:
            return score, "explicit_match"
        if score == max_score or count == max_count:
            return score, "complete_by_limits"
        return score, "in_range"
    if complete or count >= max_count or score + max(0, min_count - count) > max_score:
        return score, "out_of_range"
    return score, "partial"


def rank(row):
    return (not row["retry_factors"], "-fixed" in PureWindowsPath(row["file"]).stem.lower(), row["file"])


def analyze(rows):
    target = [row for row in rows if row["group"] == "brutal_plus"]
    controls = [row for row in rows if row["group"] in {"weekly", "normal"}]
    directory = [row for row in rows if row.get("directory_scan")]
    unique = {}
    for row in sorted((row for row in target if row["status"] == "read"), key=rank):
        key = row["tier"], row["tracker_sha256"]
        reference = unique.setdefault(key, row)
        if reference is not row:
            row["duplicate_of"] = reference["file"]
        retry = row["retry_factors"]
        factors = set(retry) if retry else set(row["tracker_ids"]) | set(row["evidence"])
        row["source"] = "retry_list" if retry else "tracker"
        row["factors"] = sorted(factors)
        row["score"], row["score_check"] = compare_score(row["tier"], factors, bool(retry))
        min_score, max_score, min_count, max_count = BRACKETS[row["tier"]]
        row.update(min_score=min_score, max_score=max_score, min_factors=min_count, max_factors=max_count)

    validation = {}
    for group in ("weekly", "normal", "retry"):
        candidates = unique.values() if group == "retry" else controls
        samples = {row["tracker_sha256"]: row for row in candidates if row["status"] == "read"
                   and (row["retry_factors"] if group == "retry" else row["group"] == group)}
        # These weekly labels can activate other mutator effects during play.
        rotating = {"Chaos Studios", "Gift Exchange"}
        comparable = 0
        matches, extras, available = Counter(), Counter(), Counter()
        examples = []
        for row in samples.values():
            expected = set(row["retry_factors"] if group == "retry" else row["expected"])
            if group == "weekly" and expected & rotating:
                continue
            comparable += 1
            detected = set(row["evidence"])
            available.update(expected)
            matches.update(detected & expected)
            extras.update(detected - expected)
            if detected - expected:
                examples.append({"file": row["file"], "expected": sorted(expected),
                                 "extra": sorted(detected - expected)})
        validation[group] = {
            "unique_replays": len(samples), "compared_replays": comparable, "expected_occurrences": dict(available),
            "matching_evidence": dict(matches), "extra_evidence": dict(extras), "extra_examples": examples,
        }

    per_tier = {}
    for tier in BRACKETS:
        files = [row for row in target if row["tier"] == tier]
        replays = [row for row in unique.values() if row["tier"] == tier]
        status = Counter(row["score_check"] for row in replays)
        per_tier[tier] = {
            "indexed_files": len(files), "read_files": sum(row["status"] == "read" for row in files),
            "unique_replays": len(replays), "with_factors": sum(bool(row["factors"]) for row in replays),
            "checks": dict(status),
        }
    return target, {
        "indexed_files": len(target), "read_files": sum(row["status"] == "read" for row in target),
        "unique_replays": len(unique), "with_factors": sum(bool(row["factors"]) for row in unique.values()),
        "checks": dict(Counter(row["score_check"] for row in unique.values())), "per_tier": per_tier,
        "checks_by_file": dict(Counter(row.get("score_check", row["status"]) for row in target)),
        "factor_occurrences": dict(Counter(factor for row in unique.values() for factor in row["factors"])),
        "control_read_status": dict(Counter(f"{row['group']}:{row['status']}" for row in controls)),
        "directory_scan": {
            "files": len(directory), "statuses": dict(Counter(row["status"] for row in directory)),
            "errors": [{"file": row["file"], "error": row["error"]} for row in directory if row["status"] == "error"],
        },
        "validation": validation,
    }


def write_report(output, target, summary):
    output.mkdir(parents=True, exist_ok=True)
    fields = (
        "file", "map", "tier", "status", "duplicate_of", "source", "factors", "score", "score_check",
        "min_score", "max_score", "min_factors", "max_factors", "retry_factors", "tracker_ids", "evidence",
        "build", "protocol", "tracker_sha256", "error",
    )
    with (output / "replays.csv").open("w", encoding="utf-8-sig", newline="") as handle:
        writer = csv.DictWriter(handle, fields, extrasaction="ignore")
        writer.writeheader()
        for row in sorted(target, key=lambda item: (item["tier"], item["file"])):
            writer.writerow({key: json.dumps(value, ensure_ascii=False) if isinstance(value, (list, dict))
                             else value for key, value in row.items()})
    (output / "summary.json").write_text(json.dumps(summary, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")


def main():
    cli = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    cli.add_argument("--db", type=Path, help="SQLite replay index or backup")
    cli.add_argument("--replay-root", action="append", type=Path, default=[], help="Scan a replay folder recursively")
    cli.add_argument("--output", type=Path, default=ROOT / "build/mutator-audit")
    cli.add_argument("--windows-mount", default="/mnt", help="WSL mount directory for Windows drive letters")
    cli.add_argument("--workers", type=int, default=min(os.cpu_count() or 1, 8))
    cli.add_argument("--controls-per-map", type=int, default=8, help="Maximum normal Brutal validation replays per map")
    args = cli.parse_args()
    if not args.db and not args.replay_root:
        cli.error("specify --db or --replay-root")
    for root in args.replay_root:
        if not root.is_dir():
            cli.error(f"replay directory does not exist: {root}")
    inputs = read_index(args.db, args.controls_per_map) if args.db else []
    if args.replay_root:
        seen = {replay_path(row[2], args.windows_mount).absolute() for row in inputs}
        inputs.extend(read_folders(args.replay_root, seen))
    if not inputs:
        cli.error("no replay files found")
    print(f"Reading {len(inputs)} replay files.", flush=True)
    with ProcessPoolExecutor(max_workers=args.workers) as pool:
        rows = []
        for row in pool.map(inspect, inputs, [args.windows_mount] * len(inputs), chunksize=8):
            rows.append(row)
            if len(rows) % 250 == 0:
                print(f"Read {len(rows)}/{len(inputs)} replays.", flush=True)
    target, summary = analyze(rows)
    write_report(args.output, target, summary)
    print(f"Identified factors in {summary['with_factors']}/{summary['unique_replays']} unique Brutal+ replays.")
    print(f"Score checks: {summary['checks']}")
    print(f"Reports: {args.output / 'replays.csv'} and {args.output / 'summary.json'}")


if __name__ == "__main__":
    main()
