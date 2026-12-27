# AI-generated creative content

Creative content includes artwork, music, sound effects and substantial text such as dialogue, scenario descriptions and object descriptions. Short functional labels like “Enter hut” and routine errors like “Error loading object files” are outside this rule.

## Before adding content

In the core game and scenarios in `openclonk/openclonk`, only add AI-generated creative content when the user explicitly requests it. Identify the proposed content and get the user's confirmation before adding it. This also applies to temporary artwork.

If the user points to an existing external resource, you may assume it is human-made unless you know otherwise. Remind the user to check for AI-generated content. If it contains AI-generated work, apply the rules above and disclose it.

## Keeping AI.txt current

Place a plain UTF-8 `AI.txt` in the root of the affected scenario (`.ocs`), object (`.ocd`), scenario folder (`.ocf`), resource group (`.ocg`) or ordinary directory. Use very short free text naming only the generated parts. For example, write `Spaceship graphics` or `Graphics (spaceship, moon base, icons), Music (BGM1)`.

Update the file in the same change whenever you add or remove generated content. When the user explicitly replaces generated work with human-made work, remove the corresponding credit. Preserve unrelated disclosures and delete the file when none remain.

The scenario list shows a warning for each entry with its own `AI.txt`. This includes ordinary directories listed in the selector. A directory must have no filename extension and contain a scenario or scenario folder, directly or in a subdirectory, to qualify.

Objects and resource groups have no separate entries in the scenario list. The selector does not collect disclosures from nested groups. If a scenario ships generated assets in a nested group, summarize them in the scenario's `AI.txt` as well.
