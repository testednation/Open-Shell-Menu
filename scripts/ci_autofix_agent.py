#!/usr/bin/env python3
"""
UltraShell Autonomous CI Issue Fixer Agent (Zero External Python Dependencies).

- Reads a tracked issue from `testednation/Open-Shell-Menu`.
- Uses configured LLM API secret (`GEMINI_API_KEY`, `OPENAI_API_KEY`, or `ANTHROPIC_API_KEY`)
  via pure Python `urllib.request` to propose minimal, targeted search-and-replace patches.
- Enforces strict safety guardrails:
  - Never edits `.github/`, `scripts/ci_*`, or `.git/`.
  - Never introduces `#include <sstream>` (preserves WinXP SP3 5.01 PE audit compliance).
  - Never deletes unit tests or modifies more than 5 files in one patch.
- If no LLM API secret is configured, posts a one-time setup instruction comment and exits
  cleanly so CI stays green while alerting the maintainer.
"""

import argparse
import json
import os
import pathlib
import re
import sys
import urllib.error
import urllib.request
from typing import Any, Dict, List, Optional, Tuple

REPO_ROOT = pathlib.Path(__file__).resolve().parent.parent
DEFAULT_REPO = os.environ.get("GITHUB_REPOSITORY", "testednation/Open-Shell-Menu")

FORBIDDEN_PREFIXES = (".github/", "scripts/ci_", ".git/", "dist/", "build-")
MAX_FILES_PER_PATCH = 5
MAX_CONTEXT_CHARS = 55000

MODULE_FILES: Dict[str, List[str]] = {
    "mod:mft-search": [
        "include/openshell/search_query.hpp",
        "src/mft/search_query.cpp",
        "include/openshell/mft_index.hpp",
        "tests/openshell_tests.cpp",
    ],
    "mod:hook": [
        "include/openshell/hook_api.h",
        "src/hook/openshell_hook_win32.cpp",
    ],
    "mod:taskbar": [
        "include/openshell/shell_win32.hpp",
        "src/menu/shell_win32.cpp",
        "include/openshell/settings.hpp",
        "src/core/settings.cpp",
    ],
    "mod:settings": [
        "include/openshell/settings.hpp",
        "src/core/settings.cpp",
        "tests/openshell_tests.cpp",
    ],
    "mod:skins": [
        "include/openshell/skin.hpp",
        "src/core/skin.cpp",
    ],
    "mod:plugins": [
        "include/openshell/plugin_host.hpp",
        "src/core/plugin_host.cpp",
        "include/openshell/rss_feed.hpp",
        "src/core/rss_feed.cpp",
    ],
    "mod:powertoys": [
        "include/openshell/powertoys.hpp",
        "src/core/powertoys.cpp",
        "src/menu/powertoys_win32.cpp",
    ],
    "mod:installer": [
        "installer/UltraShell.iss",
        "CMakeLists.txt",
    ],
    "mod:menu": [
        "include/openshell/menu_model.hpp",
        "src/core/menu_model.cpp",
        "include/openshell/lnk_resolver.hpp",
        "src/core/lnk_resolver.cpp",
        "include/openshell/settings.hpp",
        "src/core/settings.cpp",
    ],
}


def http_json(method: str, url: str, headers: Dict[str, str], payload: Optional[Dict[str, Any]] = None) -> Any:
    data = json.dumps(payload).encode("utf-8") if payload is not None else None
    req = urllib.request.Request(url, data=data, headers=headers, method=method)
    try:
        with urllib.request.urlopen(req, timeout=120) as resp:
            raw = resp.read().decode("utf-8")
            return json.loads(raw) if raw.strip() else {}
    except urllib.error.HTTPError as e:
        body = e.read().decode("utf-8", errors="replace")
        raise RuntimeError(f"HTTP {method} {url} failed ({e.code}): {body[:500]}") from e


def gh_api(method: str, path: str, token: str, payload: Optional[Dict[str, Any]] = None) -> Any:
    headers = {
        "Accept": "application/vnd.github+json",
        "Authorization": f"Bearer {token}",
        "User-Agent": "UltraShell-CI-AutoFix/5.6",
        "X-GitHub-Api-Version": "2022-11-28",
    }
    if payload is not None:
        headers["Content-Type"] = "application/json"
    return http_json(method, f"https://api.github.com{path}", headers, payload)


def write_output(key: str, val: str) -> None:
    out_path = os.environ.get("GITHUB_OUTPUT")
    if out_path:
        with open(out_path, "a", encoding="utf-8") as fh:
            fh.write(f"{key}={val}\n")


def select_context_files(labels: List[str], body: str) -> List[str]:
    picked: List[str] = []
    # 1. Explicit backticked repo paths from issue body
    for m in re.finditer(r"`((?:include|src|tests|installer)/[A-Za-z0-9_./-]+)`", body or ""):
        rel = m.group(1)
        if (REPO_ROOT / rel).is_file() and rel not in picked:
            picked.append(rel)
    # 2. Module defaults
    for lb in labels:
        for rel in MODULE_FILES.get(lb, []):
            if (REPO_ROOT / rel).is_file() and rel not in picked:
                picked.append(rel)
    if not picked:
        picked = ["include/openshell/settings.hpp", "src/core/settings.cpp", "src/core/menu_model.cpp"]
    return picked[:6]


def build_prompt(issue_num: int, title: str, body: str, files: List[str]) -> str:
    blobs: List[str] = []
    used = 0
    for rel in files:
        p = REPO_ROOT / rel
        if not p.is_file():
            continue
        text = p.read_text(encoding="utf-8", errors="replace")
        if used + len(text) > MAX_CONTEXT_CHARS:
            remain = MAX_CONTEXT_CHARS - used
            if remain < 1500:
                break
            text = text[:remain] + "\n/* ... truncated for context budget ... */\n"
        blobs.append(f"=== FILE: {rel} ===\n{text}")
        used += len(text)

    files_ctx = "\n\n".join(blobs)
    return f"""You are an expert C17/C++20 Win32 systems engineer maintaining UltraShell (zero-dependency reimplementation of Open-Shell).

STRICT ULTRASHELL ENGINEERING RULES:
1. ZERO external dependencies (no ATL, no Boost, no third-party libraries). Pure C17 / C++20 STL + stock Win32 APIs only.
2. NEVER `#include <sstream>` (breaks Windows XP SP3 5.01 PE import audit by pulling Vista+ condition variable APIs).
3. Any Vista/Win7/Win10/Win11 API (`dwmapi.dll`, `comdlg32.dll`, `winhttp.dll`, `GetDpiForSystem`, etc.) MUST be loaded dynamically with `LoadLibraryW`/`GetModuleHandleW` + `GetProcAddress` cast through `reinterpret_cast<void*>`.
4. NEVER modify `.github/` workflows or delete existing tests.
5. Make the smallest, cleanest, self-contained fix possible. If the issue is vague, not reproducible, requires large architectural redesign, or cannot be safely fixed from the provided files, set `cannot_fix_reason` and leave `edits` empty.

ISSUE #{issue_num}: {title}
---
{(body or '')[:3000]}
---

SOURCE FILES:
{files_ctx}

Respond ONLY with a single valid JSON object (no markdown fences, no commentary outside JSON) with this exact schema:
{{
  "summary": "Short 1-2 sentence summary of the fix",
  "cannot_fix_reason": "",
  "edits": [
    {{
      "file": "relative/path/to/file.cpp",
      "search": "exact contiguous existing lines to match verbatim",
      "replace": "exact replacement lines"
    }}
  ]
}}
"""


def call_llm(prompt: str) -> Tuple[str, str]:
    gemini_key = os.environ.get("GEMINI_API_KEY", "").strip()
    if gemini_key:
        model = os.environ.get("GEMINI_MODEL", "gemini-2.5-pro")
        url = f"https://generativelanguage.googleapis.com/v1beta/models/{model}:generateContent?key={gemini_key}"
        payload = {
            "contents": [{"role": "user", "parts": [{"text": prompt}]}],
            "generationConfig": {"temperature": 0.1, "responseMimeType": "application/json"},
        }
        res = http_json("POST", url, {"Content-Type": "application/json"}, payload)
        text = res["candidates"][0]["content"]["parts"][0]["text"]
        return f"Gemini ({model})", text

    openai_key = os.environ.get("OPENAI_API_KEY", "").strip()
    if openai_key:
        model = os.environ.get("OPENAI_MODEL", "gpt-4.1")
        payload = {
            "model": model,
            "temperature": 0.1,
            "response_format": {"type": "json_object"},
            "messages": [{"role": "user", "content": prompt}],
        }
        res = http_json(
            "POST",
            "https://api.openai.com/v1/chat/completions",
            {"Content-Type": "application/json", "Authorization": f"Bearer {openai_key}"},
            payload,
        )
        return f"OpenAI ({model})", res["choices"][0]["message"]["content"]

    anthropic_key = os.environ.get("ANTHROPIC_API_KEY", "").strip()
    if anthropic_key:
        model = os.environ.get("ANTHROPIC_MODEL", "claude-sonnet-4-20250514")
        payload = {
            "model": model,
            "max_tokens": 4096,
            "temperature": 0.1,
            "messages": [{"role": "user", "content": prompt}],
        }
        res = http_json(
            "POST",
            "https://api.anthropic.com/v1/messages",
            {
                "Content-Type": "application/json",
                "x-api-key": anthropic_key,
                "anthropic-version": "2023-06-01",
            },
            payload,
        )
        return f"Anthropic ({model})", res["content"][0]["text"]

    return "", ""


def extract_json_object(raw: str) -> Dict[str, Any]:
    s = raw.strip()
    if s.startswith("```"):
        s = re.sub(r"^```(?:json)?\s*", "", s)
        s = re.sub(r"\s*```$", "", s)
    start = s.find("{")
    end = s.rfind("}")
    if start < 0 or end <= start:
        raise ValueError("LLM response did not contain a JSON object")
    return json.loads(s[start : end + 1])


def validate_and_apply_edits(edits: List[Dict[str, Any]]) -> Tuple[List[str], Optional[str]]:
    if not edits:
        return [], "No edits returned"
    touched: List[str] = []
    staged: Dict[pathlib.Path, str] = {}

    for edit in edits:
        rel = (edit.get("file") or "").strip().replace("\\", "/")
        search = edit.get("search")
        replace = edit.get("replace")
        if not rel or not isinstance(search, str) or not isinstance(replace, str) or not search:
            return [], f"Malformed edit entry for '{rel}'"
        if rel.startswith("/") or ".." in rel.split("/"):
            return [], f"Blocked unsafe path traversal: {rel}"
        if any(rel.startswith(pfx) for pfx in FORBIDDEN_PREFIXES):
            return [], f"Blocked edit to protected path: {rel}"
        if "#include <sstream>" in replace or "#include<sstream>" in replace:
            return [], f"Blocked `#include <sstream>` in {rel} (breaks WinXP SP3 PE import audit)"

        abs_p = (REPO_ROOT / rel).resolve()
        if not str(abs_p).startswith(str(REPO_ROOT.resolve())) or not abs_p.is_file():
            return [], f"Target file does not exist inside repo: {rel}"

        cur = staged.get(abs_p, abs_p.read_text(encoding="utf-8"))
        count = cur.count(search)
        if count != 1:
            return [], f"Search hunk in {rel} matched {count} times (must match exactly once)"
        staged[abs_p] = cur.replace(search, replace, 1)
        if rel not in touched:
            touched.append(rel)
        if len(touched) > MAX_FILES_PER_PATCH:
            return [], f"Patch exceeds maximum allowed files ({MAX_FILES_PER_PATCH})"

    for abs_p, new_text in staged.items():
        abs_p.write_text(new_text, encoding="utf-8")
    return touched, None


def post_once_comment(repo: str, issue_num: int, token: str, marker: str, body: str) -> None:
    try:
        comments = gh_api("GET", f"/repos/{repo}/issues/{issue_num}/comments?per_page=30", token)
        if any(marker in (c.get("body") or "") for c in comments):
            return
        gh_api("POST", f"/repos/{repo}/issues/{issue_num}/comments", token, {"body": body})
    except Exception as e:
        print(f"[WARN] Could not post issue comment: {e}", file=sys.stderr)


def main() -> int:
    ap = argparse.ArgumentParser(description="UltraShell CI Auto-Fix Agent")
    ap.add_argument("--repo", default=DEFAULT_REPO)
    ap.add_argument("--issue", type=int, required=True)
    args = ap.parse_args()

    token = os.environ.get("GITHUB_TOKEN") or os.environ.get("GH_TOKEN") or ""
    if not token:
        print("[ERROR] GITHUB_TOKEN is required.", file=sys.stderr)
        write_output("status", "error")
        return 1

    has_llm = any(os.environ.get(k, "").strip() for k in ("GEMINI_API_KEY", "OPENAI_API_KEY", "ANTHROPIC_API_KEY"))
    if not has_llm:
        print("[AUTOFIX] No LLM API secret configured (GEMINI_API_KEY / OPENAI_API_KEY / ANTHROPIC_API_KEY).")
        marker = "<!-- ultrashell-autofix-setup-hint -->"
        post_once_comment(
            args.repo,
            args.issue,
            token,
            marker,
            f"{marker}\n### UltraShell Auto-Fix CI Ready (API Key Needed)\n\n"
            "This issue is triaged and queued for autonomous patching + Linux/Win64/WinXP-SP3 PE verification + PR auto-merge.\n\n"
            "To activate autonomous code generation, add any one of these repository secrets under "
            "**Settings -> Secrets and variables -> Actions**:\n"
            "- `GEMINI_API_KEY` (Recommended)\n"
            "- `OPENAI_API_KEY`\n"
            "- `ANTHROPIC_API_KEY`\n\n"
            "Once added, re-run the **UltraShell Auto Issue Watcher & Auto-Fix** workflow or re-apply the `auto-fix` label.",
        )
        write_output("status", "no_api_key")
        return 0

    iss = gh_api("GET", f"/repos/{args.repo}/issues/{args.issue}", token)
    title = iss.get("title") or ""
    body = iss.get("body") or ""
    labels = [lb.get("name", "") for lb in iss.get("labels", [])]

    files = select_context_files(labels, body)
    print(f"[AUTOFIX] Analyzing issue #{args.issue}: '{title}' with files: {files}")
    prompt = build_prompt(args.issue, title, body, files)

    provider, raw_resp = call_llm(prompt)
    print(f"[AUTOFIX] Received response from {provider} ({len(raw_resp)} chars).")

    parsed = extract_json_object(raw_resp)
    cannot = (parsed.get("cannot_fix_reason") or "").strip()
    summary = (parsed.get("summary") or "Automated fix").strip()
    edits = parsed.get("edits") or []

    if cannot or not edits:
        reason = cannot or "Model determined no safe minimal patch applies."
        print(f"[AUTOFIX] Skipping patch: {reason}")
        gh_api(
            "POST",
            f"/repos/{args.repo}/issues/{args.issue}/comments",
            token,
            {
                "body": f"### UltraShell Auto-Fix Analysis ({provider})\n\n"
                        f"Marked for human review — automatic patch not applied:\n> {reason}\n"
            },
        )
        new_labels = sorted((set(labels) - {"auto-fix"}) | {"needs-human-review"})
        gh_api("PATCH", f"/repos/{args.repo}/issues/{args.issue}", token, {"labels": new_labels})
        write_output("status", "skipped")
        return 0

    touched, err = validate_and_apply_edits(edits)
    if err:
        print(f"[AUTOFIX] Guardrail/patch rejection: {err}")
        gh_api(
            "POST",
            f"/repos/{args.repo}/issues/{args.issue}/comments",
            token,
            {
                "body": f"### UltraShell Auto-Fix Guardrail Check ({provider})\n\n"
                        f"Generated patch was rejected before build:\n> `{err}`\n"
            },
        )
        write_output("status", "rejected")
        return 0

    pathlib.Path("/tmp/autofix_summary.md").write_text(
        f"## Automated Fix for #{args.issue}\n\n"
        f"- **Provider:** {provider}\n"
        f"- **Summary:** {summary}\n"
        f"- **Files Modified:** {', '.join(f'`{f}`' for f in touched)}\n\n"
        f"Closes #{args.issue}\n",
        encoding="utf-8",
    )
    print(f"[AUTOFIX] Applied patch cleanly to: {touched}")
    write_output("status", "patched")
    write_output("summary", summary.replace("\n", " ")[:180])
    return 0


if __name__ == "__main__":
    sys.exit(main())
