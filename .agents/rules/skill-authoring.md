---
trigger: glob
globs: ".agents/**"
---
# Skill, Rule & Hook Authoring Standards

Whenever creating or updating a skill (`.agents/skills/*/SKILL.md`), rule (`.agents/rules/*.md`), or `AGENTS.md` (including during `/learn`, `-s`, or `-sync`):

1. **Abstract before persisting (never record literal symptoms):**
   - Bad: *"User said pipes spawn too low, raise them to 3.6 m."*
   - Good: **Anti-Pattern** (error class) → **Invariant** (general architectural rule) → **Verification gate** (test / auditor / visual proof).
2. **Required sections in every `SKILL.md`:**
   - Valid YAML frontmatter (`name` lowercase hyphenated, concise third-person `description` stating *what* and *when*).
   - Core workflow & invariants.
   - `## Anti-Patterns (Never Do)` — 3–8 concrete forbidden shortcuts/failure modes.
   - `## Verification` — exact deterministic command and/or visual inspection gate (`read_file` on rendered output).
3. **Progressive disclosure & sizing:**
   - Keep `SKILL.md` concise (~35–70 lines). Move bulky specs, schemas, or prompts into `references/` and link them.
   - Never duplicate general programming advice or rules already in `AGENTS.md`.
4. **Automate deterministic checks:**
   - If a rule is a mechanical file/header/command boundary (e.g. header isolation, config protection), enforce it in `.agents/hooks/guard_invariants.py` (`.agents/hooks.json`) instead of relying only on prose.
