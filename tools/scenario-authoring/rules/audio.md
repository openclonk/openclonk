# Sounds, ambience and music

[Task router](../AGENTS.md)

Read for impacts, loops, biome ambience or a soundtrack. Prerequisites: [scripting](scripting.md); for a custom asset see [custom objects](custom-objects.md).

- Reuse existing names from `planet/Sound.ocg` before adding assets. Sound namespaces follow nested `.ocg` folders and use `::` in calls; omit the `.wav`/`.ogg` extension.
- Put custom sounds in scenario-local `Sound.ocg/`, optionally with namespaced `.ocg` subfolders. Put custom `.ogg` music in scenario-local `Music.ocg/`. Preserve attribution/license information for imported assets.
- Object-local `Sound` attenuates with viewport distance. Choose global sound only for genuinely global feedback. For a world location without an object use `SoundAt`.
- This checkout's `System.ocg/NamedParams.c` wraps positional Sound arguments with an options proplist. Use the actual lowercase keys (`volume`, `loop_count`, `player`, `pitch`, etc.), not invented `Volume`/`Loop` properties.
- Start a loop once and stop it in the same context. Do not start a fresh loop every frame; update parameters intentionally and clean up on state changes/destruction.
- `Music` takes a filename **with extension**, unlike `Sound`. `SetPlayList` chooses filenames/categories and optional transitions; it respects the player's music preference. Do not force audio on.
- Ambience may already manage music per environment. Decide who owns music selection so a manual song and the ambience manager do not fight each other.
- Audio must not determine synchronized gameplay. Sound availability and playback return values vary between clients/configurations; use game state to decide outcomes.
- Test audibility near/far, pause/state change, loop stop, sound disabled and music disabled. A screenshot and a muted smoke run do not verify audio.

```c
// Sound.ocg/Slime.ocg/Bounce1.ogg and Bounce2.ogg
Sound("Slime::Bounce*", { volume = 65 });

// Reuse native ambience loop; call from the same object to stop it.
Sound("Environment::WindLoop", { loop_count = 1, volume = 35 });
Sound("Environment::WindLoop", { loop_count = -1 });

// With Music.ocg/SlimeCavern.ogg supplied by this scenario:
Music("SlimeCavern.ogg", true, 1500);
```

## Sources and working patterns

| Topic | Read |
| --- | --- |
| Scenario asset groups / namespaces | [scenario files](../../../docs/sdk/scenario/index.xml) |
| Positional API and scope | [Sound](../../../docs/sdk/script/fn/Sound.xml), [SoundAt](../../../docs/sdk/script/fn/SoundAt.xml), [actual named-parameter wrapper](../../../planet/System.ocg/NamedParams.c) |
| Music / transitions / playlists | [Music](../../../docs/sdk/script/fn/Music.xml), [SetPlayList](../../../docs/sdk/script/fn/SetPlayList.xml) |
| Reverb and other modifiers | [sound modifiers](../../../docs/sdk/script/SoundModifiers.xml) |
| Native material impact | [Ruby](../../../planet/Objects.ocd/Items.ocd/Resources.ocd/Ruby.ocd/Script.c) |
| Deployed tool sound | [Balloon](../../../planet/Objects.ocd/Items.ocd/Tools.ocd/Balloon.ocd/Script.c) |
| Environment-dependent ambience/music | [Ambience](../../../planet/Objects.ocd/Environment.ocd/Ambience.ocd/Script.c), [AmbienceSound](../../../planet/Objects.ocd/Environment.ocd/Ambience.ocd/AmbienceSound.ocd/Script.c) |
| Small scenario-local sound asset | [Sandbox Warp](../../../planet/Tutorials.ocf/Sandbox.ocs/Sound.ocg/Warp.ogg) |

When docs and wrappers disagree, inspect [engine sound implementation](../../../src/game/C4GameScript.cpp), `NamedParams.c`, and a current caller together.
