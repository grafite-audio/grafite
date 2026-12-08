/* Test the actual browser controller without browser/runtime dependencies. */
"use strict";

const assert = require("node:assert/strict");
const fs = require("node:fs");
const path = require("node:path");
const vm = require("node:vm");

const source = fs.readFileSync(path.join(__dirname,
  "../../apps/synth/web/synth.js"), "utf8");

function harness(resources) {
  class Element {
    constructor() {
      this.children = [];
      this.handlers = new Map();
      this.classList = { toggle() {}, add() {}, remove() {} };
      this.value = "";
      this.style = {};
      this.disabled = false;
    }
    append(...children) { this.children.push(...children); }
    replaceChildren(...children) { this.children = children; }
    addEventListener(name, fn) { this.handlers.set(name, fn); }
    setAttribute() {}
    fire(name, event = {}) {
      return this.handlers.get(name)({ target: this, preventDefault() {}, ...event });
    }
  }
  const elements = new Map();
  const element = id => {
    if (!elements.has(id)) elements.set(id, new Element());
    return elements.get(id);
  };
  element("velocity").value = "100";
  element("token").value = "a".repeat(32);
  const calls = [];
  const jobs = [];
  const state = id => ({ frame_end: 48000, voices: [], active_tails: 0,
    master_effective: 0.1, sustain: false, wheel: 0, bend: 0, mapped_cc: 0,
    sequence: id, parameters: [{ id: 10, target: id * 1000 }] });
  const schema = { parameters: [{ id: 10, key: "filter_cutoff",
    label: "Cutoff", minimum: 20, maximum: 10000, default: 1000 }] };
  let pendingReads = 0;
  let panicPosts = 0;
  let fail = null;
  let hold = null;
  const transport = async (url, method = "GET") => {
    calls.push([method, url]);
    if (hold && hold.url === url) {
      const gate = hold;
      hold = null;
      await gate.promise;
    }
    if (fail === url) {
      fail = null;
      throw new Error("simulated failure");
    }
    if (url === "/v1/status") return { api_version: 1, running: true,
      rate: 48000, backend: "null", virtual_midi: resources[0].virtual_midi,
      parameter_control: true, global_panic: true,
      panic_pending: pendingReads > 0 };
    if (url === "/v1/panic" && method === "POST") {
      panicPosts++;
      pendingReads = 2;
      return {};
    }
    if (url === "/v1/instruments") return { instruments: resources };
    const match = url.match(/^\/v1\/instruments\/(\d+)\/(.+)$/);
    assert.ok(match, url);
    if (method === "POST") {
      if (match[2] === "panic") {
        panicPosts++;
        pendingReads = 2;
      }
      return {};
    }
    if (match[2] === "parameters") return JSON.parse(JSON.stringify(schema));
    if (match[2] === "state") {
      const result = state(Number(match[1]));
      result.panic_pending = pendingReads > 0;
      if (pendingReads) pendingReads--;
      result.panic_batches = panicPosts;
      return result;
    }
    throw new Error(url);
  };
  const windowHandlers = new Map();
  const documentHandlers = new Map();
  const document = { getElementById: element,
    createElement: () => new Element(), hidden: false,
    addEventListener: (name, fn) => documentHandlers.set(name, fn) };
  const ctx = vm.createContext({ document,
    window: { addEventListener: (name, fn) => windowHandlers.set(name, fn) },
    performance: { now: () => 1000 },
    setTimeout: fn => jobs.push(fn), setInterval() {}, transport });
  vm.runInContext(source, ctx);
  vm.runInContext("request = transport", ctx);
  const run = script => vm.runInContext(script, ctx);
  async function drain() {
    for (let count = 0; count < 1000; count++) {
      if (jobs.length) await jobs.shift()();
      else if (!run("busy")) return;
      else await Promise.resolve();
    }
    throw new Error("controller did not drain");
  }
  return { element, calls, run, drain,
    key: (type, code, options = {}) => {
      let prevented = false;
      windowHandlers.get(type)({ code, target: { closest: () => null },
        preventDefault: () => { prevented = true; }, ...options });
      return prevented;
    },
    blur: () => windowHandlers.get("blur")(),
    hide: () => { document.hidden = true;
      documentHandlers.get("visibilitychange")(); },
    connect: async () => { element("token").value = "a".repeat(32);
      await element("connect").fire("submit"); },
    select: id => { element("instrument-select").value = String(id);
      element("instrument-select").fire("change"); },
    fail: url => { fail = url; },
    hold: url => { let release; const promise = new Promise(resolve => {
      release = resolve; }); hold = { url, promise }; return release; } };
}

const resource = (id, virtual_midi = true) => ({ id, name: "Synth " + id,
  kind: "subtractive_synth", voices: 8, channel: 1,
  virtual_midi, parameter_control: true, panic_control: true });
const base = id => "/v1/instruments/" + id;

async function main() {
  const h = harness([resource(1), resource(2)]);
  await h.connect();
  assert.equal(h.run("instrument.id"), 1);
  assert.equal(h.element("instrument-select").disabled, false);
  assert.equal(h.run("controls.get(10).target"), 1000);

  // Hold a POST in flight, then queue a parameter and switch.
  const resume = h.hold(base(1) + "/notes/60?velocity=100");
  h.run('press("a", 60); press("b", 60)');
  h.run('controls.get(10).slider.value = "500"; controls.get(10).slider.fire("input")');
  h.select(2);
  assert.equal(h.run("instrument.id"), 1);
  assert.equal(h.element("instrument-select").disabled, true);
  h.run('press("blocked", 62)');
  resume();
  await h.drain();
  assert.equal(h.run("instrument.id"), 2);
  assert.equal(h.run("controls.get(10).target"), 2000);
  assert.deepEqual(h.calls.filter(c => c[0] === "POST").map(c => c[1]), [
    base(1) + "/notes/60?velocity=100",
    base(1) + "/notes/60?velocity=0",
    h.calls.find(c => c[1].startsWith(base(1) + "/parameters/10?"))[1]
  ]);
  assert.equal(h.run("held.size"), 0);
  h.run('controls.get(10).slider.value = "400"; controls.get(10).slider.fire("input")');
  await h.drain();
  assert.ok(h.calls.some(c => c[1].startsWith(base(2) + "/parameters/10?")));
  h.run('requestPanic()');
  await h.drain();
  assert.equal(h.calls.filter(c => c[1].endsWith("/panic")).at(-1)[1],
    base(2) + "/panic");

  // A read failure must leave the previous selection and schema intact.
  h.fail(base(1) + "/state");
  h.select(1);
  await h.drain();
  assert.equal(h.run("instrument.id"), 2);
  assert.equal(h.run("uncertain"), false);

  // Failed release prevents a switch; reconnect retains the old identity.
  h.run('press("x", 65)');
  await h.drain();
  h.fail(base(2) + "/notes/65?velocity=0");
  h.select(1);
  await h.drain();
  assert.equal(h.run("instrument.id"), 2);
  assert.equal(h.run("uncertain"), true);
  assert.equal(h.element("instrument-select").disabled, true);
  await h.connect();
  assert.equal(h.run("instrument.id"), 2);
  assert.equal(h.run("uncertain"), true);
  h.run("requestPanic()");
  await h.drain();
  assert.equal(h.run("uncertain"), false);
  h.select(1);
  await h.drain();
  assert.equal(h.run("instrument.id"), 1);

  const mixed = harness([resource(1, false), resource(2)]);
  await mixed.connect();
  assert.equal(mixed.element("velocity").disabled, true);
  assert.match(mixed.element("midi-mode").textContent, /Physical MIDI/);
  assert.equal(mixed.key("keydown", "KeyZ"), false);
  assert.equal(mixed.key("keyup", "KeyZ"), false);
  mixed.select(2);
  await mixed.drain();
  assert.equal(mixed.element("velocity").disabled, false);
  mixed.select(1);
  await mixed.drain();
  assert.equal(mixed.element("panic").disabled, false);
  assert.equal(mixed.element("panic-all").disabled, false);
  mixed.run("requestPanic()");
  assert.equal(mixed.element("panic").disabled, true);
  assert.equal(mixed.element("velocity").disabled, true);
  await mixed.drain();
  assert.equal(mixed.calls.filter(c => c[0] === "POST" &&
    c[1] === base(1) + "/panic").length, 1);
  assert.equal(mixed.element("panic").disabled, false);
  mixed.element("panic-all").fire("click");
  assert.equal(mixed.element("panic").disabled, true);
  await mixed.drain();
  assert.equal(mixed.calls.filter(c => c[0] === "POST" &&
    c[1] === "/v1/panic").length, 1);
  assert.equal(mixed.run("panicPending"), null);

  // A requested emergency must survive a failed ordinary POST in flight.
  const interrupted = harness([resource(1)]);
  await interrupted.connect();
  const notePath = base(1) + "/notes/60?velocity=100";
  const finishNote = interrupted.hold(notePath);
  interrupted.fail(notePath);
  interrupted.run('press("pending", 60); requestPanic()');
  finishNote();
  await interrupted.drain();
  assert.deepEqual(interrupted.calls.filter(c => c[0] === "POST").map(c => c[1]),
    [notePath, base(1) + "/panic"]);
  assert.equal(interrupted.run("uncertain"), false);

  const single = harness([resource(1)]);
  await single.connect();
  assert.equal(single.element("instrument-select").disabled, true);
  assert.equal(single.element("panic-all").disabled, true);
  assert.equal(single.element("velocity").disabled, false);
  single.run('press("single", 60); release("single")');
  await single.drain();
  assert.deepEqual(single.calls.filter(c => c[0] === "POST").map(c => c[1]), [
    base(1) + "/notes/60?velocity=100", base(1) + "/notes/60?velocity=0"
  ]);
  // Real browser event handlers: chromatic mapping, polyphony, repeat,
  // focus/shortcut suppression, source deduplication and focus loss.
  const keyboard = harness([resource(1)]);
  await keyboard.connect();
  assert.equal(keyboard.run("keys.size"), 37);
  assert.equal(keyboard.run("computer.size"), 25);
  assert.equal(keyboard.run("keys.get(61).style.left"), (100 * 8 / 22) + "%");
  assert.equal(keyboard.run("keys.get(61).style.width"), (100 * 0.6 / 22) + "%");
  assert.equal(keyboard.run("keys.get(60).children[0].textContent"), "Z");
  assert.equal(keyboard.run("keys.get(61).children[0].textContent"), "S");
  assert.equal(keyboard.run("keys.get(72).children[0].textContent"), "Q");
  assert.equal(keyboard.run("keys.get(84).children[0].textContent"), "I");

  assert.equal(keyboard.key("keydown", "KeyZ", { ctrlKey: true }), false);
  assert.equal(keyboard.key("keydown", "KeyS",
    { target: { closest: () => ({}) } }), false);
  assert.equal(keyboard.key("keydown", "KeyZ"), true);
  assert.equal(keyboard.key("keydown", "KeyZ", { repeat: true }), false);
  assert.equal(keyboard.key("keydown", "KeyS"), true);
  assert.equal(keyboard.key("keydown", "KeyX"), true);
  assert.equal(keyboard.key("keydown", "KeyQ"), true);
  assert.equal(keyboard.key("keydown", "Digit2"), true);
  assert.equal(keyboard.key("keydown", "KeyI"), true);
  keyboard.run('press("pointer-1", 60)');
  assert.equal(keyboard.key("keyup", "KeyZ",
    { target: { closest: () => ({}) } }), true);
  keyboard.run('release("pointer-1")');
  keyboard.key("keyup", "KeyS");
  keyboard.key("keyup", "KeyX");
  keyboard.key("keyup", "KeyQ");
  keyboard.key("keyup", "Digit2");
  keyboard.key("keyup", "KeyI");
  await keyboard.drain();
  assert.deepEqual(keyboard.calls.filter(c => c[0] === "POST").map(c => c[1]),
    [60, 61, 62, 72, 73, 84].map(n => base(1) + "/notes/" + n + "?velocity=100")
      .concat([60, 61, 62, 72, 73, 84].map(n =>
        base(1) + "/notes/" + n + "?velocity=0")));
  keyboard.key("keydown", "KeyV");
  keyboard.blur();
  await keyboard.drain();
  assert.equal(keyboard.run("held.size"), 0);
  assert.equal(keyboard.calls.at(-1)[1], base(1) + "/notes/65?velocity=0");
  keyboard.key("keydown", "KeyB");
  keyboard.hide();
  await keyboard.drain();
  assert.equal(keyboard.run("held.size"), 0);
  assert.equal(keyboard.calls.at(-1)[1], base(1) + "/notes/67?velocity=0");
  console.log("grafite_synth web controller PASS (selection, recovery, keyboard, capabilities)");
}

main().catch(error => { console.error(error); process.exitCode = 1; });
