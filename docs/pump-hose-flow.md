# Pump hose flow

Build the client from this checkout, then open the test rig from the repository root.

```sh
python tools/run_pump_hose_flow.py
python tools/run_pump_hose_flow.py lava --build path/to/build
```

On Windows, `tools\run_pump_hose_flow.cmd` accepts the same arguments. The rig starts with water. Use the buttons in the upper-right corner to select water, oil, lava, or acid. **No Input** empties the source barrel. The pump keeps running until the liquid already in both hoses reaches the outlet. Pass `empty` to start with a dry rig. **Disconnect Outlet** detaches the hose from the receiver barrel and leaves the open end on the ground. **Reconnect Outlet** puts it back.

To capture the water-to-oil transition, run

```sh
python tools/run_pump_hose_flow.py water --switch-to oil --capture-frame 330 --out build/pump-hose-captures
```

Captures from the test rig include [mixed water and oil](screenshots/pump-hose-flow/mixed.png), [draining after No Input](screenshots/pump-hose-flow/draining.png), [water](screenshots/pump-hose-flow/water.png), [oil](screenshots/pump-hose-flow/oil.png), [lava](screenshots/pump-hose-flow/lava.png), [acid](screenshots/pump-hose-flow/acid.png), and [no input from startup](screenshots/pump-hose-flow/empty.png).

## Liquid textures

The default hose strip lives in `PipeLine.ocd/Graphics.png`. Add a dedicated strip as `GraphicsName.png` and give that liquid a `["Name"]` entry in `LiquidHoseStyles`. Use `["Name", RGB(r, g, b)]` to tint the strip. Lay out the art horizontally so it can repeat along the hose. Acid demonstrates the grayscale `GraphicsLiquid.png` fallback, tinted with the material's average texture color.

Empty hose is 3 landscape pixels wide. Continuous flow fills the hose to a uniform width of 6 pixels, including across a change of liquid. Only the boundary between a filled section and an empty section tapers. The intake delivers liquid to the pump. The outlet then carries it to the receiver in arrival order. Switching the pump off holds the liquid in the hoses. Shortening pushes excess liquid toward the outlet on the next pump step. Extending adds empty hose at that end.
