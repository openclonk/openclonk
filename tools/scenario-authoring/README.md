# Native scenario authoring kit

Start at [AGENTS.md](AGENTS.md) for task-specific rules.

## Commands

```sh
# Structural + C4Script grammar check
python3 tools/scenario-authoring/check.py path/to/Scenario.ocs --syntax

# Isolated headless or hidden-window GUI run / capture
python3 tools/oc_run.py --mode gui --unthrottled --seed 1 \
  --actions "f60:world:map.png;f60:screen:hud.png;f65:quit" path/to/Scenario.ocs

# Frame-scheduled SATestRun fixture (see examples/Behavior.ocs)
python3 tools/scenario-authoring/run_tests.py tools/scenario-authoring/examples/Behavior.ocs \
  --output build/scenario-tests/bounce-headless
python3 tools/scenario-authoring/run_tests.py tools/scenario-authoring/examples/Behavior.ocs \
  --mode capture --output build/scenario-tests/bounce-capture

# Kit self-tests
python3 -m unittest discover -s tools/scenario-authoring/tests -v
python3 tools/scenario-authoring/check_links.py
```

See [validation](rules/validation.md) and [testing](rules/testing.md) for details. Keep generated run outputs in ignored build directories; never commit private player profiles.
