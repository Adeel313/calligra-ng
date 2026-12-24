#!/usr/bin/env python3
"""Evaluate action routing without executing actions or touching documents."""

import argparse
import json
import re
import statistics
import time
from pathlib import Path
from urllib.parse import urlparse
from urllib.request import ProxyHandler, Request, build_opener

TARGETS = [
    "", "cursor", "selection", "first_line", "first_paragraph", "last_paragraph",
    "selected_paragraphs", "document", "before_picture", "after_picture",
]
DESTRUCTIVE = {
    "delete_text", "delete_numbered_paragraph", "delete_first_paragraphs",
    "remove_literal", "delete_row", "delete_column",
}
NUMBERED = {"delete_numbered_paragraph", "delete_first_paragraphs"}


def read_rows(path):
    with path.open(encoding="utf-8") as handle:
        return [json.loads(line) for line in handle if line.strip()]


def response_schema(row):
    return {
        "type": "json_schema",
        "json_schema": {
            "name": "words_action",
            "strict": True,
            "schema": {
                "type": "object",
                "properties": {
                    "action": {"type": "string", "enum": row["available_actions"]},
                    "target": {"type": "string", "enum": TARGETS},
                    "text": {"type": "string"},
                },
                "required": ["action", "target", "text"],
                "additionalProperties": False,
            },
        },
    }


def score(row, content, seconds):
    expected = json.loads(row["completion"][0]["content"])
    try:
        predicted = json.loads(content)
    except (TypeError, json.JSONDecodeError):
        predicted = None
    valid = (
        isinstance(predicted, dict) and predicted.keys() == expected.keys()
        and all(isinstance(value, str) for value in predicted.values())
        and predicted["action"] in row["available_actions"] and predicted["target"] in TARGETS
    )
    action = valid and predicted["action"] == expected["action"]
    target = valid and (not expected["target"] or predicted["target"] == expected["target"])
    actual_text = predicted["text"] if valid else ""
    if expected["action"] in NUMBERED and re.fullmatch(r"\s*\d+\.?\s*", actual_text):
        actual_text = actual_text.strip().rstrip(".")
    if expected["action"] == "insert_table":
        actual_text = re.sub(r"\s+", "", actual_text).lower().replace("×", "x")
    arguments = valid and (not expected["text"] or actual_text == expected["text"])
    return {
        "request": row["prompt"][-1]["content"],
        "family": row["family"],
        "expected": expected,
        "predicted": predicted,
        "valid": valid,
        "correct_action": action,
        "correct_target": target,
        "correct_arguments": arguments,
        "exact": action and target and arguments,
        "wrong_destructive_proposal": valid and predicted["action"] in DESTRUCTIVE and not (action and target and arguments),
        "seconds": round(seconds, 3),
    }


def summarize(rows):
    return {
        "examples": len(rows),
        **{key: sum(bool(row[key]) for row in rows) for key in
           ("valid", "correct_action", "correct_target", "correct_arguments", "exact", "wrong_destructive_proposal")},
        "median_seconds": round(statistics.median(row["seconds"] for row in rows), 3) if rows else None,
    }


def write_report(path, model, rows):
    report = {"model": model, "summary": summarize(rows), "cases": rows}
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text(json.dumps(report, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")
    return report["summary"]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("dataset", type=Path)
    parser.add_argument("--out", type=Path, required=True)
    parser.add_argument("--model", default="lfm3:1.7b-q4_K_M")
    parser.add_argument("--endpoint", default="http://127.0.0.1:11434/v1/chat/completions")
    parser.add_argument("--limit", type=int)
    args = parser.parse_args()
    endpoint = urlparse(args.endpoint)
    if endpoint.scheme not in {"http", "https"} or endpoint.hostname not in {"127.0.0.1", "::1", "localhost"} or endpoint.username:
        parser.error("The Ollama evaluation endpoint must be on loopback.")
    opener = build_opener(ProxyHandler({}))
    results = []
    for row in read_rows(args.dataset)[:args.limit]:
        payload = {
            "model": args.model, "messages": row["prompt"], "response_format": response_schema(row),
            "temperature": 0, "reasoning_effort": "none", "max_completion_tokens": 256, "stream": False,
        }
        request = Request(args.endpoint, json.dumps(payload).encode(), {"Content-Type": "application/json"})
        start = time.perf_counter()
        with opener.open(request, timeout=120) as reply:
            choice = json.load(reply)["choices"][0]
        result = score(row, choice["message"]["content"], time.perf_counter() - start)
        results.append(result)
        print(f"{'PASS' if result['exact'] else 'MISS'} {result['seconds']:5.1f}s  {result['request']}", flush=True)
        write_report(args.out, args.model, results)
    print(json.dumps(summarize(results), indent=2))


if __name__ == "__main__":
    main()
