"use strict";
const assert = require("node:assert/strict");
const {CommandQueue, KeyboardState, sectionFor} =
  require("../../examples/instruments/subtractive/panel_web/panel.js");

const queue = new CommandQueue();
assert.equal(queue.add("set", ["master.gain", 0.1]), true);
assert.equal(queue.add("set", ["master.gain", 0.2]), true);
assert.equal(queue.items.length, 1);
queue.add("note_on", [60]);
queue.add("set", ["master.gain", 0.15]);
queue.add("note_off", [60]);
assert.deepEqual(queue.items, [
  {action:"set", args:["master.gain", 0.2]},
  {action:"note_on", args:[60]},
  {action:"set", args:["master.gain", 0.15]},
  {action:"note_off", args:[60]},
]);
queue.clear();
for (let i=0; i<64; i++)
  assert.equal(queue.add("set", [i%2 ? "master.gain" : "filter.cutoff", i]), true);
assert.equal(queue.add("set", ["filter.drive", 2]), false);
for (let i=0; i<64; i++) assert.equal(queue.add("note_off", [i]), true);
assert.equal(queue.add("note_off", [64]), false);
assert.equal(queue.items.length, 128);
queue.clear();
assert.equal(queue.shift(), undefined);

const emitted = [];
const keyboard = new KeyboardState((action,args) => {
  emitted.push([action,...args]); return true;
});
keyboard.press("key:A", 60);
keyboard.press("mouse:1", 60);
keyboard.press("key:A", 60);
keyboard.release("key:A");
assert.deepEqual(emitted, [["note_on",60]]);
keyboard.press("key:S", 62);
keyboard.release("mouse:1");
keyboard.releaseAll();
assert.deepEqual(emitted, [
  ["note_on",60], ["note_on",62], ["note_off",60], ["note_off",62],
]);
assert.equal(keyboard.sources.size, 0);
const refused = new KeyboardState(() => false);
refused.press("key:A",60);
assert.equal(refused.sources.size, 0);
assert.equal(sectionFor("osc3.frequency"),"Oscillator 3");
assert.equal(sectionFor("osc1.level"),"Mixer & feedback");
assert.equal(sectionFor("feedback.enabled"),"Mixer & feedback");
assert.equal(sectionFor("filter.modulation_enabled"),"Modulation");
assert.equal(sectionFor("filter_env.release"),"Filter contour");
assert.equal(sectionFor("contour.release_mode"),"Amplitude & release");
assert.equal(sectionFor("filter.drive"),"Ladder filter");
assert.equal(sectionFor("master.gain"),"Articulation & master");
console.log("subtractive panel frontend PASS (bounded intent, MIDI edges, control grouping)");
