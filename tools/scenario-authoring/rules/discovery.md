# From an idea to a playable brief

[Routes](../AGENTS.md) · [Structure](scenario-structure.md) · [Objects](custom-objects.md) · [Materials](materials.md)

1. Reflect the central player fantasy in one sentence. Preserve the unusual part of the idea.
2. Ask 2–3 useful questions at a time, prioritizing decisions that change implementation. Offer 2–3 concrete options, mark a recommended default, and explicitly welcome a custom answer.
3. Distinguish necessary questions from optional preferences. Continue source research/prototyping while optional answers are pending. Do not silently interpret silence as approval for a consequential choice.
4. Ask about the first minute of play before decorative details: what does the player do, what changes, and what makes it interesting?
5. Turn answers into a short local brief: confirmed requirements, proposed defaults, unresolved choices, acceptance tests. Update the brief when the user changes direction.
6. If the user says “just build it,” use sensible stated defaults for reversible choices; do not force a questionnaire.
7. Ask new questions when a prototype reveals a real tradeoff, not just to fill every category below.

## Example: “A slime world where users dig out slime blocks and they bounce around”

First response could be:

> You dig through a soft landscape and release bouncing slime chunks. Three choices will shape the first prototype:
>
> - What are the chunks? **Collectible bouncy items (recommended)**, hostile little creatures, or moving platforms you can stand on?
> - What is the goal? **Deliver 10 chunks to a collector (recommended)**, build a route across the slime, or explore an open sandbox?
> - How should slime feel? **Diggable solid ground that releases chunks (recommended)**, a flowing goo, or a springy surface that launches players?
>
> Mix these ideas or describe something different—custom answers are welcome.

After answers, ask the next relevant questions: do chunks calm down when collected; can they split; should they hurt players; can they escape into tunnels; what earns progress? Offer behavior defaults (finite lifetime vs persistent, gentle bounce vs chaotic ricochets, solo vs cooperative) only when useful.

Explain engine consequences in ordinary language: landscape pixels cannot individually bounce as rigid bodies. A diggable material can release objects; object callbacks implement bouncing. A liquid material and a moving-platform object are different implementations. Prototype the smallest version that preserves the requested experience.

## Useful question families

| Concern | Concrete choices to offer |
| --- | --- |
| Progress | collect/deliver a target amount; reach an exit; survive waves; sandbox |
| Failure | respawn with tools; restart from checkpoint; limited lives |
| Players | solo; cooperative shared goal; competing teams |
| Terrain | fixed handcrafted layout; seeded procedural layout; hybrid landmarks plus variation |
| Objects | collectible item; creature with AI; structure/platform |
| Materials | diggable solid; liquid; indestructible boundary; hazardous pocket |
| Resources | plentiful experimentation; limited logistics; escalating upgrades |
| Tone | friendly toy; dangerous exploration; puzzle; combat |
| Controls | existing item interaction; normal construction; custom action only if necessary |

## Brief and acceptance criteria

Record behavior, not just nouns: “digging slime emits a TestSlime object; it rebounds on ground contact; collecting it stops bouncing; delivery increments progress once.” Turn each clause into a [small test](testing.md). Keep aesthetic acceptance separate from behavioral assertions and inspect it in a screenshot.
