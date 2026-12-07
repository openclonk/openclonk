# Repository agent entry point

For OpenClonk scenarios, maps, materials, scripts, custom objects, dialogue, audio,
and gameplay tests, start at [native scenario authoring](tools/scenario-authoring/AGENTS.md).
It routes each task to short, focused rules. Read only the relevant linked files.

Cursor loads [.cursor/rules/scenario-authoring.mdc](.cursor/rules/scenario-authoring.mdc)
on every turn. Before creating or editing a scenario or custom object, follow that
rule and read the router plus the task's linked rule files.

For maintaining those rules as you learn, read [rule maintenance](tools/scenario-authoring/rules/maintenance.md).
