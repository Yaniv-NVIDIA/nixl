# SPDX-License-Identifier: Apache-2.0
"""Select requests, then one physical CMX base-object key per selected request.

Input: [{"id": "prompt-0", "attention_keys": ["32-or-64-lowercase-hex", ...]}, ...].
Keys must be unique across requests; NIXL itself has no inference-request identity.
"""
import argparse
import json
from pathlib import Path
import random


def select(rows: list[dict], every: int, seed: int) -> list[tuple[str, str]]:
    """Return (request id, base-object key) for every Nth request in input order."""
    if every < 1:
        raise ValueError("every must be positive")
    owners: dict[str, str] = {}
    ids: set[str] = set()
    for row in rows:
        rid = row["id"]
        if rid in ids or not row["attention_keys"]:
            raise ValueError("Request IDs must be unique and attention keys nonempty")
        ids.add(rid)
        for key in row["attention_keys"]:
            if len(key) not in (32, 64) or any(c not in "0123456789abcdef" for c in key):
                raise ValueError("Expected a physical 16/32-byte base-object key in hex")
            if key in owners and owners[key] != rid:
                raise ValueError("Shared keys cannot express an exact per-request fault rate")
            owners[key] = rid
    return [(row["id"], random.Random(f'{seed}:{row["id"]}').choice(row["attention_keys"]))
            for i, row in enumerate(rows) if (i + 1) % every == 0]


if __name__ == "__main__":
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("input", type=Path)
    p.add_argument("output", type=Path)
    p.add_argument("--every", type=int, required=True)
    p.add_argument("--seed", type=int, default=20261129)
    p.add_argument("--generation", required=True)
    p.add_argument("--grace-queries", type=int, choices=[0, 1], default=0)
    p.add_argument("--repeat", action="store_true", help="Re-arm loss after each successful PUT for repeated prompts")
    a = p.parse_args()
    if not a.generation or any(c.isspace() for c in a.generation):
        p.error("generation must be a nonempty token")
    chosen = select(json.loads(a.input.read_text()), a.every, a.seed)
    text = f'generation {a.generation}\n' + ''.join(f'{key} {a.grace_queries}' + (' repeat' if a.repeat else '') + '\n' for _, key in chosen)
    temp = a.output.with_suffix(a.output.suffix + ".tmp")
    temp.write_text(text)
    temp.replace(a.output)
    print(json.dumps({"selected_requests": len(chosen), "request_ids": [rid for rid, _ in chosen]}))
