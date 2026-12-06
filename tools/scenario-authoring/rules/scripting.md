# C4Script: write code for this checkout

[Task router](../AGENTS.md)

Read for any `Script.c`, `Map.c`, `Objects.c` or `System.ocg/*.c` change. Next: [callbacks](callbacks.md), [effects](effects.md), [custom objects](custom-objects.md).

- Treat C4Script as its own language, not JavaScript or C++. Use `func`, `var`, `local`, `static`, arrays and proplists. Proplist literals use `=`: `{ amount = 3 }`. Use `nil`, not `null`; there are no floating-point literals. Preserve precision with scaled integers.
- Use `if/else`, not JavaScript's `condition ? a : b`. This checkout supports `??` for nil fallback. Do not substitute `||` when zero/false is meaningful.
- Declare parameter types to catch wrong arguments. Optional omitted arguments become `nil`. Check the function implementation when the SDK and actual diagnostics disagree.
- Distinguish definition IDs (`Rock`), object instances (`rock`), and general proplists. `Rock->Hit()` has definition context and cannot safely call instance-only movement functions.
- `obj->Fn()` requires a function; `obj->~Fn()` tolerates an absent optional callback. It does not justify ignoring a missing mandatory object: check `obj` before use.
- `local` stores definition/object properties; `static` is shared state. Do not use static state for per-object cooldowns or per-player progress. Initialize mutable per-instance arrays/proplists deliberately.
- Object-context coordinates are commonly relative to that object; scenario/global coordinates are landscape coordinates. Check each API. Keep map coordinates separate from landscape coordinates and use explicit speed precision ([maps](maps.md)).
- Localize player-facing strings with `$Key$` and `StringTblUS.txt`. Keep debug `Log()` messages stable and machine-readable.
- If reusing a library with `#include`, preserve its lifecycle using `inherited(...)`/`_inherited(...)` where appropriate. `_inherited` tolerates a missing predecessor; do not suppress a required dependency with it.
- For scenario-only modifications to existing definitions, place `#appendto DefinitionID` in the scenario's `System.ocg`. Avoid `#appendto *` unless the change truly applies to every definition.
- Do not remove an object and then call more methods on it. Treat stored object references as nullable after removal. Guard delayed work against vanished targets.

```c
func RewardForSize(int pieces)
{
    if (pieces >= 70) return 60;
    if (pieces >= 50) return 40;
    if (pieces >= 20) return 10;
    return 0;
}
```

This pure function is suitable for a fast script test; object movement, material queries and UI require engine context. Read [testing](testing.md) before calling a lightweight parse result a gameplay pass.

## Find the exact contract

| Question | Source |
| --- | --- |
| Syntax, types, nil, operators | [language index](../../../docs/sdk/script/index.xml), [types](../../../docs/sdk/script/Typechecks.xml), [operators](../../../docs/sdk/script/operatoren.xml) |
| Context, argument types, optional parameters | [functions](../../../docs/sdk/script/Funcs.xml), [calls](../../../docs/sdk/script/FuncCall.xml) |
| Inheritance and extension | [object scripts](../../../docs/sdk/definition/script.xml), [appendto](../../../docs/sdk/script/AppendTo.xml), [inherited](../../../docs/sdk/script/fn/inherited.xml) |
| Locals, static state and properties | [named variables](../../../docs/sdk/script/NamedVar.xml), [properties](../../../docs/sdk/definition/properties.xml) |
| Engine builtin really accepts which parameters? | [object builtins](../../../src/object/C4ObjectScript.cpp), [game builtins](../../../src/game/C4GameScript.cpp), [script builtins](../../../src/script/C4Script.cpp) |
| Library overload changes a builtin's interface? | [named Sound parameters](../../../planet/System.ocg/NamedParams.c), [scenario GameCall wrapper](../../../planet/System.ocg/Action.c) |

Paths above are repository sources, not promises that every SDK example is current. Search the current definition and callers before adapting an example.
