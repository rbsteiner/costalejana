---
name: close-slice
description: Closes the current slice. Runs the full checks, maps results to acceptance criteria, runs the reviewers, measures token usage and drafts the docs/PROCESS.md entry for the author's approval. Only run when the author invokes it.
disable-model-invocation: true
---

# Close slice

Run these steps in order. Keep every step's output short: summaries, not logs.

## 1. Identify the slice

- Slice number and name (SPEC 4.9). If it is not obvious from the session, ask.
- Base commit: the last commit before this slice started. If unsure, show `git log --oneline -15` and ask the author to confirm.

## 2. Run the checks

- Run `scripts/test.sh`. Report only: pass/fail per layer, and the relevant lines of any failure.
- If anything fails, stop here. The slice cannot be closed.

## 3. Map results to acceptance criteria

For every criterion assigned to this slice in SPEC 4.9, one row:

| ID | Status | Evidence |
|---|---|---|

Status is one of: `pass` (automated test name as evidence), `manual` (the author must check it; say exactly what to do), `pending` (cannot be verified yet; say why, e.g. no CI remote).

## 4. Review

- Run the `code-reviewer` and `security-reviewer` subagents once, on `git diff <base>..HEAD`.
- Fix blockers and critical/high findings before continuing, in separate commits. List every other finding with its resolution: fixed, accepted (with reason) or deferred.

## 5. Measure usage

- A slice may span several sessions (for example, after restarting Claude Code). Measure all of them, not only the last one.
- Run `bunx ccusage@20.1.2 session --json` and extract **only** the sessions of this project whose activity falls between the base commit (step 1) and now: tokens and cost per session, and the total. Filter the output; do not read it in full. Check the field names on one entry before filtering.
- Subagent usage may or may not be included depending on how logs are stored; say which, if you can tell.
- **Never estimate usage yourself.** If the command fails, or the sessions cannot be attributed to this project and time range, write `not measured` and the reason.
- ccusage is an approved development tool, not a project dependency.

## 6. Ask the author

Ask, in one message, and wait for the answers:
1. Manual checks from step 3: done? Result?
2. Did you notice any agent mistake not listed below?
3. The `/usage` reading at the start and end of the session, if you took it (optional, for cross-checking).

## 7. Draft the PROCESS.md entry

Draft it with this template and show it to the author. Be factual and brief; no self-praise.

```markdown
## Slice N: <name>

- Date: YYYY-MM-DD
- Commits: <base>..<head> (<count> commits)
- Usage: <tokens> tokens, <cost> (ccusage, <n> sessions) | /usage: <start> to <end> (author, optional)
- Biggest context consumers: <what loaded the context most, if known>
- Acceptance criteria: <n> pass, <n> manual, <n> pending (<IDs pending and why>)
- Spec issues found: <contradictions or errors in the docs found during the slice, or "none">
- Agent mistakes: <what happened, how it was detected>
- Changes made because of them: <rule added to CLAUDE.md, new test, threshold recorded, etc.>
- Review findings: <n> fixed, <n> accepted, <n> deferred
```

## 8. Commit

Only after the author approves the entry:
- Append it to `docs/PROCESS.md`.
- Commit with `docs: close slice N (<name>)`.

Do not edit any other doc in this step. If the slice requires changes to PRODUCT.md, SPEC.md or ADRs, list them as proposals for the author.
