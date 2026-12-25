#!/usr/bin/env python3
"""
UltraShell Automated Upstream Open-Shell Issue Watcher & Local Issue Triager.

- Read-only against upstream `Open-Shell/Open-Shell-Menu` (NEVER writes to upstream).
- Syncs newly active actionable upstream issues into `testednation/Open-Shell-Menu`,
  skipping issues already resolved in UltraShell or already tracked locally.
- Classifies issues into UltraShell codebase modules and selects an open `auto-fix`
  issue for the downstream CI auto-fix & auto-merge job.
- Pure Python 3 standard library (zero external pip dependencies).
"""

import argparse
import json
import os
import re
import sys
import urllib.error
import urllib.parse
import urllib.request
from typing import Any, Dict, List, Optional, Set, Tuple

UPSTREAM_REPO = "Open-Shell/Open-Shell-Menu"
DEFAULT_FORK_REPO = os.environ.get("GITHUB_REPOSITORY", "testednation/Open-Shell-Menu")

# Upstream Open-Shell issues already resolved in UltraShell (v5.0 - v5.6)
ALREADY_SOLVED_IN_ULTRASHELL: Dict[int, str] = {
    123:  "v5.6.0: IncludedFolders custom search folder prefix filter in MFT SearchOptions & settings.ini",
    138:  "v5.6.0: Per-User non-admin installation mode in installer/UltraShell.iss (PrivilegesRequiredOverridesAllowed=dialog)",
    297:  "v5.0.0: Direct local NTFS $MFT + USN Journal instant file search (Everything/UltraSearch-style)",
    438:  "v5.6.0: Complete -help / --help / /? command-line reference dialog in UltraShellMenu.exe",
    766:  "v5.4.0: Independent Watermark-Free Shell & Full-Width Pinned Taskbar (Windows 11 compatible)",
    907:  "v5.6.0: Type-to-search from anywhere inside the Start Menu (WM_CHAR forwarding)",
    1140: "v5.4.0: Uncombined live running window buttons on UltraShell Independent Taskbar",
    1681: "v5.6.0: Complete -help / --help / /? CLI reference dialog in UltraShellMenu.exe",
    1780: "v5.0.0: Official Zero-Dependency Portable ZIP releases (Win64 & Win32-XP-SP3)",
    1975: "v5.6.0: Built-in God Mode (All Tasks) entry in System Places & Built-in Search",
    2116: "v5.6.0: Clear Recent Items List context menu action & Settings button (RankStore::clear)",
    2155: "v5.4.0: Native Win11 taskbar & independent shell compatibility without Explorer injection",
    2306: "v5.0.0: Zero-ATL instant-startup pure Win32 executable & background MFT service",
    2342: "v5.0.0: Portable ZIP distribution alongside Inno Setup installer",
    2560: "v5.6.0: Dark Mode Settings UI (WM_CTLCOLOR* + dynamic dwmapi DWMWA_USE_IMMERSIVE_DARK_MODE)",
    2564: "v5.6.0: Pure-C++20 MS-SHLLINK (.lnk) target resolver + 'Open Target Program Location (.lnk)'",
    2569: "v5.6.0: Fixed Win+Shift / Shift+Win hotkey leakage in UltraShellHook.dll",
    2571: "v5.6.0: Automatic Explorer crash/restart recovery via RegisterWindowMessageW(L'TaskbarCreated')",
    2572: "v5.6.0: Configurable Start Button activation on Mouse-Up vs Mouse-Down",
    2585: "v5.0.0: Instant startup without Explorer COM/ATL stalling",
    2590: "v5.6.0: Automatic fullscreen game/app detection dropping Independent Taskbar to HWND_BOTTOM",
    2593: "v5.6.0: Dynamic High-DPI (2K/4K) scaling for Start Button, Independent Taskbar & Plugin Dock",
    2601: "v5.4.0: Windows 11 24H2/25H2 taskbar & independent shell support",
    2604: "v5.1.0: Windows 8 Metro Start Screen style with live tiles & RSS ticker",
}

# Module routing heuristics (keyword -> (module_label, relevant_files))
MODULE_RULES: List[Tuple[str, List[str], List[str]]] = [
    ("mod:mft-search",
     ["mft", "search", "index", "usn", "ntfs", "query", "everything", "ultrasearch", "recent", "rank", "folder"],
     ["include/openshell/search_query.hpp", "src/mft/search_query.cpp", "include/openshell/mft_index.hpp", "src/mft/mft_index.cpp"]),
    ("mod:hook",
     ["hotkey", "win key", "winkey", "shift", "esc", "keyboard", "hook", "backspace", "shortcut key"],
     ["include/openshell/hook_api.h", "src/hook/openshell_hook_win32.cpp"]),
    ("mod:taskbar",
     ["taskbar", "fullscreen", "monitor", "dpi", "start button", "tray", "explorer", "shell", "wallpaper", "watermark", "pin"],
     ["include/openshell/shell_win32.hpp", "src/menu/shell_win32.cpp", "src/menu/openshell_menu_win32.cpp"]),
    ("mod:settings",
     ["setting", "dark mode", "theme", "ini", "config", "dialog", "preference", "help", "cli", "command line"],
     ["include/openshell/settings.hpp", "src/core/settings.cpp", "src/menu/openshell_menu_win32.cpp"]),
    ("mod:skins",
     ["skin", "aero", "luna", "metro", "fluent", "glass", "font", "color", "icon", "winxp", "win7", "win11"],
     ["include/openshell/skin.hpp", "src/core/skin.cpp", "src/menu/openshell_menu_win32.cpp"]),
    ("mod:plugins",
     ["plugin", "rss", "feed", "virtual desktop", "dashboard", "widget", "sysmon", "clock"],
     ["include/openshell/plugin_host.hpp", "src/core/plugin_host.cpp", "src/core/dashboard.cpp", "src/core/rss_feed.cpp"]),
    ("mod:powertoys",
     ["powertoy", "fancyzone", "color picker", "ruler", "grab", "always on top", "awake", "clipboard"],
     ["include/openshell/powertoys.hpp", "src/core/powertoys.cpp", "src/menu/powertoys_win32.cpp"]),
    ("mod:installer",
     ["install", "setup", "inno", "portable", "admin", "upgrade", "uninstall", "xp"],
     ["installer/UltraShell.iss", "scripts/build_mingw.sh", "CMakeLists.txt"]),
    ("mod:menu",
     ["start menu", "menu", "program", "shortcut", ".lnk", "god mode", "context menu", "shutdown", "power", "jump list"],
     ["include/openshell/menu_model.hpp", "src/core/menu_model.cpp", "include/openshell/lnk_resolver.hpp", "src/core/lnk_resolver.cpp", "src/menu/openshell_menu_win32.cpp"]),
]

SKIP_TITLE_PATTERNS = [
    r"\btranslation\b",
    r"\blocalization\b",
    r"\bquestion\b",
    r"\bclassic\s+ie\b",
    r"\binternet\s+explorer\b",
    r"\bexplorer\s+toolbar\b",
    r"\bclassic\s+explorer\b",
    r"\bclassis\s+explorer\b",
]


def gh_request(method: str, path: str, token: Optional[str], payload: Optional[Dict[str, Any]] = None) -> Any:
    url = f"https://api.github.com{path}"
    headers = {
        "Accept": "application/vnd.github+json",
        "User-Agent": "UltraShell-CI-IssueWatcher/5.6",
        "X-GitHub-Api-Version": "2022-11-28",
    }
    if token:
        headers["Authorization"] = f"Bearer {token}"
    data = None
    if payload is not None:
        data = json.dumps(payload).encode("utf-8")
        headers["Content-Type"] = "application/json"

    req = urllib.request.Request(url, data=data, headers=headers, method=method)
    try:
        with urllib.request.urlopen(req, timeout=30) as resp:
            raw = resp.read().decode("utf-8")
            return json.loads(raw) if raw.strip() else {}
    except urllib.error.HTTPError as e:
        err_body = e.read().decode("utf-8", errors="replace")
        raise RuntimeError(f"GitHub API {method} {path} failed ({e.code}): {err_body[:400]}") from e


def classify_issue(title: str, body: str) -> Tuple[str, List[str]]:
    hay = f"{title}\n{body or ''}".lower()
    best_mod = "mod:menu"
    best_files = ["src/menu/openshell_menu_win32.cpp", "src/core/menu_model.cpp"]
    best_hits = 0
    for mod, keywords, files in MODULE_RULES:
        hits = sum(1 for kw in keywords if kw in hay)
        if hits > best_hits:
            best_hits = hits
            best_mod = mod
            best_files = files
    return best_mod, best_files


def is_actionable_upstream_issue(issue: Dict[str, Any]) -> Tuple[bool, str]:
    if "pull_request" in issue:
        return False, "pull request"
    num = int(issue["number"])
    if num in ALREADY_SOLVED_IN_ULTRASHELL:
        return False, f"already solved ({ALREADY_SOLVED_IN_ULTRASHELL[num]})"

    title = issue.get("title") or ""
    low_title = title.lower()
    for pat in SKIP_TITLE_PATTERNS:
        if re.search(pat, low_title):
            return False, f"non-applicable scope ({pat})"

    labels = {lb.get("name", "").lower() for lb in issue.get("labels", [])}
    if labels.intersection({"invalid", "wontfix", "duplicate", "question", "classic ie", "translation"}):
        return False, f"excluded upstream label ({sorted(labels)})"

    return True, "actionable"


def find_existing_upstream_mirrors(fork_repo: str, token: Optional[str]) -> Tuple[Set[int], List[Dict[str, Any]]]:
    mirrored: Set[int] = set()
    open_autofix: List[Dict[str, Any]] = []
    for state in ("open", "closed"):
        try:
            issues = gh_request(
                "GET",
                f"/repos/{fork_repo}/issues?state={state}&per_page=100&sort=updated&direction=desc",
                token,
            )
        except RuntimeError as e:
            print(f"[WARN] Could not list {state} issues on {fork_repo}: {e}", file=sys.stderr)
            continue
        for iss in issues:
            if "pull_request" in iss:
                continue
            text = f"{iss.get('title', '')}\n{iss.get('body', '')}"
            for m in re.finditer(r"\[Upstream\s+#(\d+)\]", text, re.IGNORECASE):
                mirrored.add(int(m.group(1)))
            if state == "open":
                lbls = {lb.get("name", "") for lb in iss.get("labels", [])}
                if "auto-fix" in lbls and "needs-human-review" not in lbls:
                    open_autofix.append(iss)
    return mirrored, open_autofix


def write_github_output(key: str, value: str) -> None:
    out_path = os.environ.get("GITHUB_OUTPUT")
    if out_path:
        with open(out_path, "a", encoding="utf-8") as fh:
            fh.write(f"{key}={value}\n")


def triage_single_issue(fork_repo: str, issue_number: int, token: Optional[str], dry_run: bool) -> int:
    iss = gh_request("GET", f"/repos/{fork_repo}/issues/{issue_number}", token)
    title = iss.get("title", "")
    body = iss.get("body") or ""
    labels = {lb.get("name", "") for lb in iss.get("labels", [])}

    mod_label, files = classify_issue(title, body)
    print(f"[TRIAGE] Local issue #{issue_number}: '{title}' -> {mod_label} ({', '.join(files)})")

    if not dry_run and token:
        new_labels = sorted(labels | {mod_label, "triaged"})
        gh_request("PATCH", f"/repos/{fork_repo}/issues/{issue_number}", token, {"labels": new_labels})
        if "triaged" not in labels:
            file_list = "\n".join(f"- `{f}`" for f in files)
            comment = (
                f"### UltraShell Automated Triage\n\n"
                f"- **Module:** `{mod_label}`\n"
                f"- **Candidate UltraShell files:**\n{file_list}\n"
                f"- **Auto-Fix Status:** {'Queued for CI Auto-Fix & PE-Audit verification' if 'auto-fix' in new_labels else 'Add the `auto-fix` label to trigger automated patching + Win64/WinXP-SP3 PE verification.'}\n"
            )
            gh_request("POST", f"/repos/{fork_repo}/issues/{issue_number}/comments", token, {"body": comment})

    if "auto-fix" in labels and "needs-human-review" not in labels:
        write_github_output("target_issue", str(issue_number))
    else:
        write_github_output("target_issue", "")
    return 0


def sync_upstream_issues(fork_repo: str, token: Optional[str], max_new: int, dry_run: bool) -> int:
    print(f"[WATCHER] Reading upstream open issues from {UPSTREAM_REPO} (read-only)...")
    upstream_issues = gh_request(
        "GET",
        f"/repos/{UPSTREAM_REPO}/issues?state=open&per_page=35&sort=updated&direction=desc",
        token,
    )

    mirrored, open_autofix = find_existing_upstream_mirrors(fork_repo, token)
    print(f"[WATCHER] Found {len(mirrored)} existing upstream mirrors and {len(open_autofix)} open auto-fix issue(s) on {fork_repo}.")

    created_issues: List[int] = []
    skipped_solved = 0
    skipped_mirrored = 0
    skipped_scope = 0

    for u in upstream_issues:
        if "pull_request" in u:
            continue
        unum = int(u["number"])
        utitle = (u.get("title") or "").strip()
        if unum in mirrored:
            skipped_mirrored += 1
            continue
        ok, reason = is_actionable_upstream_issue(u)
        if not ok:
            if "already solved" in reason:
                skipped_solved += 1
            else:
                skipped_scope += 1
            print(f"  [SKIP] Upstream #{unum}: {utitle[:70]} — {reason}")
            continue

        mod_label, files = classify_issue(utitle, u.get("body") or "")
        print(f"  [CANDIDATE] Upstream #{unum} -> {mod_label}: {utitle[:80]}")

        if len(created_issues) >= max_new:
            continue

        if dry_run:
            print(f"    (dry-run) Would create tracking issue on {fork_repo} with labels ['upstream-sync', 'auto-fix', '{mod_label}']")
            created_issues.append(unum)
            continue

        if not token:
            print("[ERROR] GITHUB_TOKEN is required to create issues (use --dry-run locally without a token).", file=sys.stderr)
            return 1

        excerpt = (u.get("body") or "(No description provided)").strip()
        if len(excerpt) > 2000:
            excerpt = excerpt[:2000] + "\n\n*(truncated — see upstream link for full description)*"

        file_md = "\n".join(f"- `{f}`" for f in files)
        issue_title = f"[Upstream #{unum}] {utitle}"[:240]
        issue_body = (
            f"Automatically mirrored from read-only upstream issue: {u.get('html_url')}\n\n"
            f"### Upstream Summary\n"
            f"{excerpt}\n\n"
            f"### UltraShell Triage\n"
            f"- **Detected Module:** `{mod_label}`\n"
            f"- **Candidate Zero-Dep C17/C++20 Files:**\n{file_md}\n"
            f"- **Constraints:** Zero external dependencies, Win64 + Win32 XP SP3 (`5.01`) PE audit clean, no `<sstream>`.\n"
        )
        created = gh_request(
            "POST",
            f"/repos/{fork_repo}/issues",
            token,
            {
                "title": issue_title,
                "body": issue_body,
                "labels": ["upstream-sync", "auto-fix", "triaged", mod_label],
            },
        )
        new_num = int(created["number"])
        created_issues.append(new_num)
        print(f"    -> Created local tracking issue #{new_num} on {fork_repo}")

    print(
        f"[SUMMARY] Upstream scanned: {len(upstream_issues)} | "
        f"Already solved: {skipped_solved} | Already mirrored: {skipped_mirrored} | "
        f"Out-of-scope: {skipped_scope} | Newly queued: {len(created_issues)}"
    )

    # Pick one issue for the downstream auto-fix job (prefer newly created, else oldest open auto-fix)
    selected = ""
    if not dry_run:
        if created_issues:
            selected = str(created_issues[0])
        elif open_autofix:
            selected = str(open_autofix[-1]["number"])
    write_github_output("target_issue", selected)
    if selected:
        print(f"[WATCHER] Selected local issue #{selected} for CI Auto-Fix verification.")
    return 0


def main() -> int:
    ap = argparse.ArgumentParser(description="UltraShell upstream Open-Shell issue watcher & triager")
    ap.add_argument("--repo", default=DEFAULT_FORK_REPO, help="Target fork repo (owner/name)")
    ap.add_argument("--max-new", type=int, default=2, help="Max new upstream issues to mirror per run")
    ap.add_argument("--triage-issue", type=int, default=0, help="Triage a single local issue number instead of upstream sync")
    ap.add_argument("--dry-run", action="store_true", help="Do not create or modify any GitHub issues")
    args = ap.parse_args()

    token = os.environ.get("GITHUB_TOKEN") or os.environ.get("GH_TOKEN")
    if args.triage_issue > 0:
        return triage_single_issue(args.repo, args.triage_issue, token, args.dry_run)
    return sync_upstream_issues(args.repo, token, args.max_new, args.dry_run)


if __name__ == "__main__":
    sys.exit(main())
