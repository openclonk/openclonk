import assert from "node:assert/strict";

// Build the test world in the browser's temporary filesystem.
const scenario = `[Head]
Title=Wrapped lighting
Version=9
NoInitialize=true

[Definitions]
Definition1=Objects.ocd

[Game]
FoWEnabled=true

[Player1]
Crew=Clonk=1

[Landscape]
MapWidth=512
MapHeight=512
MapZoom=4
Planet=1
`;

export async function checkWrappedLighting(context, address) {
  const page = await context.newPage();
  try {
    await page.addInitScript(() => {
      const gl = WebGL2RenderingContext.prototype;
      const upload = gl.bufferSubData;
      const stats = window.lighting = { draws: 0, invalid: 0, widest: 0, min: Infinity, max: -Infinity };
      let left = Infinity, right = -Infinity;
      function nextFrame() {
        stats.widest = Math.max(stats.widest, right - left);
        left = Infinity;
        right = -Infinity;
        requestAnimationFrame(nextFrame);
      }
      nextFrame();
      gl.bufferSubData = function (target, offset, src, start = 0, length) {
        // DrawMetadata uploads four positions, four landscape UVs and four light UVs.
        if (target === this.ARRAY_BUFFER && (length || src.length) * src.BYTES_PER_ELEMENT === 96) {
          const program = this.getParameter(this.CURRENT_PROGRAM);
          if (program && this.getAttribLocation(program, "oc_LightTexCoord") >= 0) {
            const data = new Float32Array(src.buffer, src.byteOffset + start * src.BYTES_PER_ELEMENT, 24);
            stats.draws++;
            left = Math.min(left, data[8]);
            right = Math.max(right, data[10]);
            stats.min = Math.min(stats.min, data[8]);
            stats.max = Math.max(stats.max, data[10]);
            if (!data.subarray(16).every(v => v >= -0.001 && v <= 1.001)) stats.invalid++;
          }
        }
        return upload.apply(this, arguments);
      };
    });

    const player = "GetPlayer(GetPlayerByIndex(0))";
    const crew = player + "->GetCrew(0)";
    const zoom = width => `SetPlayerZoomByViewRange(GetPlayerByIndex(0),${width},0,PLRZOOM_Set | PLRZOOM_Direct | PLRZOOM_LimitMin | PLRZOOM_LimitMax)`;
    const actions = ["f5:script:" + zoom(640)];
    // Take quarter-lap steps so the camera tracks each crossing in both directions.
    let frame = 10;
    for (const step of [0, 1, 2, 3, 4, 5, 4, 3, 2, 1, 0, -1, -2, -3, -4]) {
      const x = ((step + 4) % 4) * 512 + 32;
      actions.push(`f${frame}:script:${crew}->SetPosition(${x},600)`,
        `f${frame}:script:${player}->SetViewTarget(${crew},true)`);
      frame += 6;
    }
    actions.push(`f${frame}:script:${zoom(3200)}`,
      `f${frame + 20}:script:Log("Wrapped lighting complete")`);
    await page.route("**/openclonk.mjs", route => route.fulfill({
      contentType: "text/javascript",
      body: `
        import instantiate from "./openclonk.mjs?original";
        export default async function(options) {
          const engine = await instantiate(options);
          const main = engine.callMain;
          engine.callMain = args => {
            const path = "/oc/tmp/Lighting.ocs";
            engine.FS.mkdirTree(path);
            engine.FS.writeFile(path + "/Scenario.txt", ${JSON.stringify(scenario)});
            return main([${JSON.stringify("--debug-actions=" + actions.join(";"))},
              ...args.map(arg => arg.endsWith("/Sandbox.ocs") ? path : arg)]);
          };
          return engine;
        }`,
    }));
    const finished = page.waitForEvent("console", {
      predicate: message => message.text().endsWith("Wrapped lighting complete"), timeout: 120_000,
    });
    await page.goto(new URL("?scenario=Sandbox&player=test", address).href);
    await finished;
    const stats = await page.evaluate(() => window.lighting);
    assert.ok(stats.draws && stats.min < 0 && stats.max > 1, JSON.stringify(stats));
    assert.ok(stats.widest >= 0.99, JSON.stringify(stats));
    assert.equal(stats.invalid, 0, JSON.stringify(stats));
    console.log("Wrapped lighting passed", stats);
  } finally {
    await page.close();
  }
}
