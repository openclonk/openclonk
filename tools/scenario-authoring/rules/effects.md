# Timers, effects and delayed behavior

[Task router](../AGENTS.md)

Read when adding bounce cooldowns, damage-over-time, AI updates, animations, buyers or scheduled tests. Prerequisite: [scripting](scripting.md). Related: [callbacks](callbacks.md), [saving](saving.md).

- Prefer a named function and `ScheduleCall` over a string evaluated by `Schedule`. Scheduling is in game frames, not wall-clock milliseconds.
- Bind callbacks deliberately. An effect added with no command target calls global callbacks; a scenario-local `func Fx...Timer` is not automatically a global callback.
- For an object-owned effect, pass the object as the command target. Put effect-local state on the effect proplist, not on an unrelated global.
- Return `FX_OK` to continue; return `FX_Execute_Kill` to stop a timer effect. A missing or unsuitable callback can silently end the behavior, so test at least two timer invocations.
- Temporary stop/start calls are part of effect interactions. Check `temp` before initialization that must happen once. Avoid paying rewards, spawning objects or deleting inventory during temporary callbacks.
- Choose the slowest acceptable interval. Do not run hundreds of unnecessary per-frame searches. Bound searches by region and type; stop effects when their purpose ends.
- Test destruction, containment, re-entry and cancellation, not just the first successful tick.

Object script example:

```c
func Initialize()
{
    AddEffect("Pulse", this, 100, 18, this);
    return true;
}

func FxPulseStart(object target, proplist fx, int temp)
{
    if (temp) return;
    fx.ticks = 0;
}

func FxPulseTimer(object target, proplist fx, int time)
{
    ++fx.ticks;
    if (fx.ticks >= 4) return FX_Execute_Kill;
    return FX_OK;
}
```

For scenario-owned behavior on another object, either use a global bridge calling `GameCall("MyScenarioTick", target, fx, time)` or place a suitable callback on an object/definition. Do not invent a scenario object solely to satisfy an assumed callback signature.

## References and examples

- [Effect lifecycle and priorities](../../../docs/sdk/script/Effects.xml), [AddEffect parameters](../../../docs/sdk/script/fn/AddEffect.xml), [ScheduleCall](../../../docs/sdk/script/fn/ScheduleCall.xml).
- [Ruby sparkle](../../../planet/Objects.ocd/Items.ocd/Resources.ocd/Ruby.ocd/Script.c): object-bound classic `Fx*` callbacks and effect-owned particle data.
- [AmbienceSound](../../../planet/Objects.ocd/Environment.ocd/Ambience.ocd/AmbienceSound.ocd/Script.c): newer `new Effect` proplist with `Construction` and `Timer`; copy one style consistently.
- [Schedule implementation](../../../planet/System.ocg/Schedule.c): actual argument forwarding and target lifetime.
- [City Life buyer](https://github.com/SvenTwo/openclonk_scenarios/blob/main/city_life/gameplay/Jobs.c): scenario bridge and one-time payment; a project example, not a generic engine builtin.
