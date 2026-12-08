# Native scenario authoring kit

Start at [AGENTS.md](AGENTS.md) for task-specific rules, [validation](rules/validation.md) for fast syntax checks, and [testing](rules/testing.md) for live `oc_ctl.py` iteration, `oc_run.py` sweeps, and `run_tests.py` fixtures.

## Kit self-tests

```sh
python3 -m unittest discover -s tools/scenario-authoring/tests -v
python3 tools/scenario-authoring/check_links.py
```

Keep generated run outputs in ignored `build/` directories; never commit private player profiles.
