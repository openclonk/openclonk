# Maintain this rule set as you learn

[Routes](../AGENTS.md) · [Validation](validation.md) · [Testing](testing.md)

1. Put native authoring knowledge in this folder.
2. Add a short rule to the narrowest relevant file. Split a file when it serves distinct tasks, not merely because it is long. Keep the entry point primarily links.
3. Link each new page from the route table and back to the entry point. Link directly to relevant neighboring rules and actual source examples.
4. Verify advice against this checkout: SDK signature, engine parser/implementation, then a working native example. If they disagree, identify the discrepancy and prefer tested engine behavior. Do not copy an online version's API assumptions.
5. Label snippets as complete fixtures or fragments. Explain required include/definition/context. Run syntax checks and, for behavior claims, a focused engine test.
6. A surprising failure deserves a regression test when it could recur. Record the failure condition and fix near the relevant rule; do not accumulate conversation transcripts or machine-specific logs in rules.
7. State validation limits. Never call a structural scan a compiler, a standalone parse a scenario link, or a headless result a visual test.
8. Keep evidence reproducible: command, fixture, expected marker and meaningful assertions. Put run outputs in ignored build/evidence directories, not in authored rules.
9. When changing a CLI, update its `--help`, tool README, relevant rule, example and tests together. Run the link checker after moving files.
10. Preserve manual work and unrelated changes. Review the commit diff; do not commit player profiles, credentials, generated runs or build trees.

## Before finishing an update

- Follow every newly added relative link and check the example exists.
- Run the tool's own unit tests and one relevant scenario case; exercise a failure path too.
- Check that the task entry route is still short.
- Note unsupported behavior honestly; create a future-work note only when it helps the next agent make a decision.

Use `python3 tools/scenario-authoring/check_links.py` to validate local Markdown destinations in this rule set and the repository entry point.
