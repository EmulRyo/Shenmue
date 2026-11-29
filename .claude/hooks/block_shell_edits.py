"""PreToolUse hook: rejects Bash and PowerShell commands that change files.

Files are changed only with the Edit and Write tools (see CLAUDE.md, "Changing
files"): edits through the shell lose backslashes, mix LF into CRLF files and
leave half-applied changes. Writing into the scratchpad or a temporary folder
(logs, dumps) stays allowed, and so do the heredocs of git and gh (commit
messages).

Input: the JSON of the hook on stdin. Exit code 2 rejects the command and shows
the message of stderr to Claude; exit code 0 lets it run.
"""

import json
import re
import sys

SCRATCH = ("/appdata/local/temp", "/tmp/", "scratchpad", "$env:temp", "$tmp", "$temp")
NULL = ("/dev/null", "$null", "nul")


def allowed_target(target):
    t = target.strip("\"'").replace("\\", "/").lower()
    if t in NULL or t.startswith("&"):
        return True
    return any(s in t for s in SCRATCH)


def looks_like_path(target):
    t = target.strip("\"'")
    return "/" in t or "\\" in t or re.search(r"\.[A-Za-z0-9]+$", t) is not None


HEREDOC = re.compile(r"<<-?\s*['\"]?(\w+)['\"]?")


def strip_heredoc_bodies(command):
    """Removes the lines of the heredocs, up to their end word, keeping the
    line that opens them."""
    lines = command.split("\n")
    out = []
    end = None
    for line in lines:
        if end is not None:
            if line.strip() == end:
                end = None
            continue
        out.append(line)
        m = HEREDOC.search(line)
        if m:
            end = m.group(1)
    return "\n".join(out)


def check(command):
    if HEREDOC.search(command):
        # Only the heredocs of git and gh (commit messages, PR bodies) are
        # allowed; their text is not a command.
        if not re.search(r"\b(git|gh)\s+\w", command):
            return "heredoc (inline code loses its backslashes)"
        command = strip_heredoc_bodies(command)

    if re.search(r"\bsed\b[^|;&\n]*\s(-[a-zA-Z]*i\b|--in-place)", command):
        return "sed -i"
    if re.search(r"\bperl\s+-[a-zA-Z]*i", command):
        return "perl -i"
    if re.search(r"\bpython3?(\.exe)?\s+-c\b", command):
        return "python -c (inline code loses its backslashes)"

    # Redirections and tee into files outside the scratchpad
    for m in re.finditer(r"\d?>>?\s*(\"[^\"]+\"|'[^']+'|[^\s;|&)<>]+)", command):
        target = m.group(1)
        if m.group(0).lstrip("0123456789").startswith(">&"):
            continue
        if looks_like_path(target) and not allowed_target(target):
            return "redirection into " + target
    for m in re.finditer(r"\btee\s+(?:-a\s+)?(\"[^\"]+\"|'[^']+'|[^\s;|&)]+)", command):
        if not allowed_target(m.group(1)):
            return "tee into " + m.group(1)

    # PowerShell writers
    if re.search(r"\b(Set-Content|Add-Content|Out-File)\b|\[(System\.)?IO\.File\]::(Write|Append)", command, re.I):
        if not any(s in command.replace("\\", "/").lower() for s in SCRATCH):
            return "Set-Content/Add-Content/Out-File outside the scratchpad"
    return None


def main():
    try:
        data = json.loads(sys.stdin.buffer.read().decode("utf-8"))
    except (ValueError, UnicodeDecodeError):
        return 0
    if data.get("tool_name") not in ("Bash", "PowerShell"):
        return 0
    command = (data.get("tool_input") or {}).get("command") or ""
    reason = check(command)
    if reason is None:
        return 0
    sys.stderr.write(
        "Blocked: " + reason + ". Change files only with the Edit or Write tools; "
        "put a script in a scratchpad file written with Write and run it "
        "(CLAUDE.md, \"Changing files\").\n")
    return 2


if __name__ == "__main__":
    sys.exit(main())
