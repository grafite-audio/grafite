"use strict";
const assert = require("node:assert/strict");
const {CommandQueue, KeyboardState, sectionFor, presentationFor, unitLabel,
  choiceLabel, sliderValue, sliderPosition, observationKind, describePatch, previewPatch} =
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
assert.equal(describePatch(null), "");
assert.equal(describePatch({status:"admitted", label:"Example", admitted:55, total:55,
  current:"master.gain"}), "admitted · Example · 55/55 scalar admissions · Check requested/applied observations");
assert.equal(describePatch({status:"rejected", admitted:12, total:55,
  current:"osc3.level", error:"queue full"}),
  "rejected · 12/55 scalar admissions · osc3.level · queue full");
assert.equal(describePatch({status:"captured", frame:1234}), "captured · Applied frame 1234");
assert.equal(previewPatch('{"format":"grafite.subtractive.patch","schema_version":1,"label":"Example","controls":{"master.gain":0.16}}'), "Example · master 0.16");
assert.equal(previewPatch('{"format":"grafite.subtractive.patch","schema_version":2,"mode":"poly","label":"Example","controls":{"master.gain":0.16}}'), "Example · Poly · master 0.16");
assert.throws(() => previewPatch('{"format":"grafite.subtractive.patch","schema_version":2,"mode":"mono","label":"Example","controls":{"master.gain":0.16}}'));
assert.match(describePatch({status:"admitted", admitted:47, total:47,
  skipped:["keyboard.glide"], preserved:[]}), /47\/47 scalar admissions · 1 unavailable skipped/);
assert.throws(() => previewPatch('{"format":"grafite.preset","schema_version":1}'));
assert.throws(() => previewPatch('{"format":"grafite.subtractive.patch","schema_version":1,"label":"Example","controls":{"master.gain":1e999}}'));

const names = [];
for (let i=1; i<=3; i++)
  for (const key of ["tune","level","enabled","waveform","range","fine"]) names.push("osc"+i+"."+key);
names.push("osc3.frequency_mode","osc3.frequency","osc3.frequency_range","modulation.mix");
for (let i=1; i<=2; i++)
  for (const key of ["modulation_depth","modulation_enabled"]) names.push("osc"+i+"."+key);
for (const source of ["noise","external","feedback"]) names.push(source+".level", source+".enabled");
names.push("noise.color", "master.tune", "keyboard.glide", "keyboard.priority",
  "keyboard.glide_mode", "keyboard.retrigger", "filter.cutoff", "filter.resonance",
  "filter.drive", "filter.contour", "filter.modulation_depth", "filter.modulation_enabled",
  "filter.keyboard_tracking", "contour.release_mode");
for (const env of ["filter_env", "amp_env"])
  for (const stage of ["attack","decay","sustain","release"]) names.push(env+"."+stage);
names.push("master.gain");
assert.equal(new Set(names).size, 55);
const counts = {};
for (const name of names) {
  const view = presentationFor(name);
  assert.ok(view.label && view.section, name);
  counts[view.section] = (counts[view.section] || 0) + 1;
}
assert.deepEqual(counts, {"Oscillator 1":4,"Oscillator 2":4,"Oscillator 3":7,
  "Mixer & feedback":13,"Modulation":7,"Articulation & master":5,
  "Ladder filter":5,"Amplitude & release":5,"Filter contour":4, master:1});
assert.deepEqual(presentationFor("feedback.enabled"),
  {section:"Mixer & feedback", mixer:"feedback", label:"Enable"});
assert.deepEqual(presentationFor("master.gain"), {section:"master", label:"Master output"});
assert.equal(unitLabel("resonance_percent"), "%");
assert.equal(unitLabel("Hz"), "Hz");
assert.equal(choiceLabel("osc3.range", "down_3"), "64′");
assert.equal(choiceLabel("osc1.range", "unison"), "8′");
assert.equal(choiceLabel("osc1.waveform", "reverse_saw"), "Reverse saw");

const time = {unit:"s", minimum:0, maximum:10, choices:[]};
const frequency = {unit:"Hz", minimum:20, maximum:18000, choices:[]};
const gain = {unit:"ratio", minimum:0, maximum:0.8, choices:[]};
const contour = {unit:"Hz", minimum:0, maximum:12000, choices:[]};
const tune = {unit:"semitones", minimum:-36, maximum:24, choices:[]};
for (const spec of [time, frequency, gain, contour, tune]) {
  assert.equal(sliderValue(spec, 0), spec.minimum);
  assert.equal(sliderValue(spec, 1000), spec.maximum);
  let prev = spec.minimum;
  for (let i=1; i<=1000; i++) {
    const value = sliderValue(spec, i);
    assert.ok(Number.isFinite(value) && value > prev);
    assert.ok(Math.abs(sliderPosition(spec, value)-i) < 1e-7);
    prev = value;
  }
}
assert.ok(Math.abs(sliderValue(time, 100)-0.01) < 1e-12);
assert.ok(Math.abs(sliderValue(frequency, 500)-600) < 1e-12);
assert.equal(sliderValue(gain, 500), 0.4);
assert.equal(sliderValue(contour, 500), 6000);

const observed = {requested:0.08, applied:0.08, requested_raw:0.08, applied_raw:0.08};
assert.equal(observationKind(gain, observed, false, true), "settled");
assert.equal(observationKind(gain, observed, true, true), "pending");
assert.equal(observationKind(gain, observed, false, false), "disconnected");
assert.equal(observationKind(gain, null, false, true), "unavailable");
assert.equal(observationKind(gain, {...observed, applied:null, applied_raw:null}, false, true), "unavailable");
assert.equal(observationKind(gain, {...observed, applied:0.09, applied_raw:0.09}, false, true), "different");
assert.equal(observationKind(gain, {...observed, applied:1, applied_raw:1}, false, true), "outside");
assert.equal(observationKind(gain, {...observed, applied:0.080000001, applied_raw:0.080000001}, false, true), "settled");
const choices = {choices:["off","on"], minimum:0, maximum:1, unit:"choice"};
assert.equal(observationKind(choices, {requested:"on", applied:"off", requested_raw:1, applied_raw:0}, false, true), "different");
assert.equal(observationKind(choices, {requested:"on", applied:null, requested_raw:1, applied_raw:2}, false, true), "outside");

console.log("subtractive panel frontend PASS (55 controls, scales, observations, bounded intent, MIDI edges, patch status and preview)");

const {keyboardLayout, dragPosition, displayValue, controllerValue,
  displayUnit, ladderDb, envelopeShape} = require("../../examples/instruments/subtractive/panel_web/panel.js");
const html = require("node:fs").readFileSync(require("node:path").join(__dirname,
  "../../examples/instruments/subtractive/panel_web/index.html"), "utf8");
const slots = [...html.matchAll(/data-slot="([^"]+)"/g)].map(m => m[1]);
assert.equal(slots.length, 55);
assert.deepEqual([...slots].sort(), [...names].sort());
assert.ok(html.includes('src="/grafite-logo.svg"'));
assert.ok(html.includes('id="managed-controls" hidden'));
assert.deepEqual([...html.matchAll(/<option value="(1|2|4|8|16)">/g)].map(m=>Number(m[1])),
  [1,2,4,8,16]);
assert.ok(html.includes('id="mute-indicator"'));
for (let start=0; start<=72; start+=12) {
  const keys = keyboardLayout(start);
  assert.equal(keys.length, 49);
  assert.equal(keys.filter(k => !k.black).length, 29);
  assert.equal(keys.filter(k => k.black).length, 20);
  assert.equal(keys[0].note, start);
  assert.equal(keys.at(-1).note, start+48);
  for (const k of keys.filter(k => k.black)) {
    assert.ok(k.left > 0 && k.left < 100);
    const seam = (k.left / 100 * 29) + 0.3;
    assert.ok(Math.abs(seam - Math.round(seam)) < 1e-10);
  }
}
assert.throws(() => keyboardLayout(37));
assert.throws(() => keyboardLayout(84));
assert.equal(dragPosition(500, -20, false), 600);
assert.equal(dragPosition(500, -20, true), 510);
assert.equal(dragPosition(999, -20, false), 1000);
assert.equal(dragPosition(5, 20, false), 0);
assert.equal(displayUnit(time), "ms");
assert.equal(displayValue(time, 0.015), 15);
assert.equal(controllerValue(time, 15), 0.015);
assert.equal(displayValue(frequency, 600), 600);
assert.ok(Math.abs(ladderDb(600,600,0,1) - 20*Math.log10(0.25)) < 1e-12);
assert.ok(Math.abs(ladderDb(600,600,100/6,1) - 20*Math.log10(1/3)) < 1e-12);
assert.equal(ladderDb(600,600,400/6,1), null);
assert.equal(ladderDb(600,600,100,1), null);
assert.equal(ladderDb(600,0,0,1), null);
const shape = envelopeShape(.015,.25,25,.18,"independent");
assert.deepEqual(shape[0], [0,0]);
assert.deepEqual(shape.at(-1), [1,0]);
assert.equal(shape[2][1], .25);
assert.ok(shape[3][0] < envelopeShape(.015,.25,25,.18,"off")[3][0]);
assert.deepEqual(envelopeShape(.015,.25,25,.25,"independent"),
  envelopeShape(.015,.25,25,.18,"decay"));
assert.equal(envelopeShape(null,.25,25,.18,"independent"), null);
assert.deepEqual(envelopeShape(0,0,0,0,"independent"), [[0,0],[0,1],[0,0],[1,0],[1,0]]);
console.log("Compact workspace PASS (55 slots, 49-key geometry, drag, units, graph previews)");
