/* GRAFITE local synth controller. No external runtime dependencies. */
"use strict";

const $ = id => document.getElementById(id);
const base = "/v1/instruments/1";
const controls = new Map();
const keys = new Map();
const held = new Map(); // input source -> MIDI note
const pending = new Map(); // latest unsent parameter per ID
const notes = []; // ordered note transitions, never coalesced
let token = "";
let status = null;
let connected = false;
let busy = false;
let panicPending = false;
let uncertain = false;
let lastPoll = 0;
let lastState = null;
let generation = 0;

function message(text, error = false) {
  $("message").textContent = text;
  $("message").classList.toggle("error", error);
}

async function request(path, method = "GET") {
  const controller = new AbortController();
  const timer = setTimeout(() => controller.abort(), 2500);
  try {
    const response = await fetch(path, {
      method, headers: { Authorization: "Bearer " + token },
      cache: "no-store", credentials: "omit", signal: controller.signal
    });
    const data = await response.json();
    if (!response.ok) throw new Error("HTTP " + response.status + ": " + data.error);
    return data;
  } finally {
    clearTimeout(timer);
  }
}

function updateAvailability() {
  const virtual = connected && status.virtual_midi && !uncertain && !panicPending;
  for (const key of keys.values()) key.disabled = !virtual;
  for (const item of controls.values()) {
    item.slider.disabled = !connected || !status.parameter_control || uncertain;
  }
  $("panic").disabled = !connected || !status.virtual_midi || panicPending;
  $("velocity").disabled = !virtual;
  $("midi-mode").textContent = !connected ? "Connect to enable the keyboard." :
    !status.virtual_midi ? "Physical MIDI or demo owns the MIDI input. Keyboard monitors notes." :
    uncertain ? "Note state uncertain. Use All sound off to recover." :
    "Virtual MIDI · channel " + status.channel;
}

function setConnected(value) {
  connected = value;
  $("connection").textContent = value ? "Connected" : "Disconnected";
  $("connection").classList.toggle("online", value);
  $("connect-button").textContent = value ? "Reconnect" : "Connect";
  updateAvailability();
}

const pitchNames = ["C", "C♯", "D", "D♯", "E", "F", "F♯", "G", "G♯", "A", "A♯", "B"];
function pitch(note) {
  return pitchNames[note % 12] + (Math.floor(note / 12) - 1);
}

function moduleName(key) {
  if (key.startsWith("filter_")) return "Filter";
  if (["attack", "decay", "sustain", "release"].includes(key)) return "Envelope";
  if (key.startsWith("vibrato_")) return "Vibrato";
  if (key.startsWith("tremolo_")) return "Tremolo";
  if (key.startsWith("wah_")) return "Wah";
  return "Amplifier";
}

function scale(p, position) {
  const t = position / 1000;
  if (position === 0) return p.minimum;
  if (position === 1000) return p.maximum;
  return p.log ? p.minimum * Math.pow(p.maximum / p.minimum, t) :
    p.minimum + (p.maximum - p.minimum) * (p.time ? Math.pow(t, 4) : t);
}

function position(p, value) {
  const t = p.log ? Math.log(value / p.minimum) / Math.log(p.maximum / p.minimum) :
    (value - p.minimum) / (p.maximum - p.minimum);
  const normalized = Math.max(0, Math.min(1, t));
  return Math.round((p.time ? Math.pow(normalized, 0.25) : normalized) * 1000);
}

function valueText(p, value) {
  return Number(value.toPrecision(5)).toString() + (p.unit ? " " + p.unit : "");
}

function buildControls(schema) {
  controls.clear();
  $("controls").replaceChildren();
  const groups = new Map();
  for (const p of schema) {
    p.log = p.minimum > 0 && (p.key === "filter_cutoff" || p.key === "filter_q");
    p.time = !p.log && ["attack", "decay", "release"].includes(p.key);
    const name = moduleName(p.key);
    if (!groups.has(name)) {
      const section = document.createElement("section");
      section.className = "module";
      const title = document.createElement("h3");
      title.textContent = name;
      section.append(title);
      $("controls").append(section);
      groups.set(name, section);
    }
    const row = document.createElement("div");
    row.className = "parameter";
    const head = document.createElement("div");
    head.className = "parameter-head";
    const label = document.createElement("label");
    label.htmlFor = "parameter-" + p.id;
    label.textContent = p.label;
    const output = document.createElement("output");
    const slider = document.createElement("input");
    slider.type = "range";
    slider.id = label.htmlFor;
    slider.min = "0";
    slider.max = "1000";
    slider.step = "1";
    slider.disabled = true;
    const item = { p, row, slider, output, target: p.default, awaiting: null,
      sentAt: 0 };
    slider.value = position(p, p.default);
    output.textContent = valueText(p, p.default);
    head.append(label, output);
    row.append(head, slider);
    groups.get(name).append(row);
    controls.set(p.id, item);
    slider.addEventListener("input", () => {
      if (!connected || uncertain || !status.parameter_control) return;
      const value = scale(p, Number(slider.value));
      pending.set(p.id, value);
      item.awaiting = value;
      item.sentAt = 0;
      row.classList.add("pending");
      output.textContent = valueText(p, value) + " …";
      pump();
    });
  }
}

function showState(state) {
  lastState = state;
  $("time").textContent = (state.frame_end / status.rate).toFixed(2) + " s";
  const active = state.voices.filter(v => v.phase === "active").length;
  const releasing = state.voices.filter(v => v.phase === "releasing").length;
  $("voices").textContent = active + " / " + releasing;
  $("tails").textContent = state.active_tails;
  $("effective").textContent = state.master_effective.toFixed(4);
  $("controllers").textContent = "Sustain: " + (state.sustain ? "on" : "off") +
    " · Wheel: " + state.wheel.toFixed(3) + " · Bend: " + state.bend.toFixed(3) +
    " · CC updates: " + state.mapped_cc + " · Snapshot: " + state.sequence;
  const grid = $("voice-grid");
  while (grid.children.length < state.voices.length) {
    grid.append(document.createElement("div"));
  }
  while (grid.children.length > state.voices.length) grid.lastChild.remove();
  state.voices.forEach((v, i) => {
    const cell = grid.children[i];
    cell.className = "voice " + v.phase;
    cell.textContent = (i + 1) + " · " + (v.phase === "idle" ? "—" : pitch(v.note));
  });
  for (const p of state.parameters) {
    const item = controls.get(p.id);
    if (!item) continue;
    item.target = p.target;
    // Do not jump the slider backwards while a local update is pending.
    if (item.awaiting !== null) {
      const acknowledged = item.sentAt &&
        Math.abs(p.target - item.awaiting) <= 1e-10 * Math.max(1, Math.abs(p.target));
      if (!pending.has(p.id) && (acknowledged ||
          (item.sentAt && performance.now() - item.sentAt > 800))) {
        item.awaiting = null;
      } else {
        continue;
      }
    }
    item.row.classList.remove("pending");
    item.slider.value = position(item.p, p.target);
    item.output.textContent = valueText(item.p, p.target);
  }
  updateKeys();
}

function updateKeys() {
  const voices = lastState ? lastState.voices : [];
  const local = new Set(held.values());
  for (const [note, key] of keys) {
    key.classList.toggle("held", local.has(note));
    key.classList.toggle("sounding", voices.some(v =>
      v.note === note && v.phase === "active"));
    key.classList.toggle("releasing", voices.some(v =>
      v.note === note && v.phase === "releasing"));
  }
}

function buildKeyboard() {
  for (let note = 48; note <= 84; ++note) {
    const key = document.createElement("button");
    key.type = "button";
    const black = [1, 3, 6, 8, 10].includes(note % 12);
    key.className = "key" + (black ? " black" : "");
    key.textContent = black ? "" : pitch(note);
    key.setAttribute("aria-label", pitch(note));
    key.disabled = true;
    key.addEventListener("pointerdown", event => {
      if (key.disabled || event.button !== 0) return;
      event.preventDefault();
      key.setPointerCapture(event.pointerId);
      press("pointer-" + event.pointerId, note);
    });
    for (const event of ["pointerup", "pointercancel", "lostpointercapture"]) {
      key.addEventListener(event, e => release("pointer-" + e.pointerId));
    }
    // Accessible activation via focused key; keyboard repeat is ignored.
    key.addEventListener("keydown", e => {
      if ((e.key === " " || e.key === "Enter") && !e.repeat && !key.disabled) {
        e.preventDefault();
        press("focus-" + note, note);
      }
    });
    key.addEventListener("keyup", e => {
      if (e.key === " " || e.key === "Enter") {
        e.preventDefault();
        release("focus-" + note);
      }
    });
    key.addEventListener("blur", () => release("focus-" + note));
    keys.set(note, key);
    $("keyboard").append(key);
  }
}

function enqueueNote(note, velocity) {
  if (notes.length >= 128) {
    // Overflow is explicit: clear queued transitions and schedule all-sound-off.
    requestPanic("Input backlog; clearing virtual notes.");
    return;
  }
  notes.push({ note, velocity });
  pump();
}

function press(source, note) {
  if (!connected || !status.virtual_midi || uncertain || panicPending ||
      held.has(source)) return;
  const already = [...held.values()].includes(note);
  held.set(source, note);
  if (!already) enqueueNote(note, Number($("velocity").value));
  updateKeys();
}

function release(source) {
  if (!held.has(source)) return;
  const note = held.get(source);
  held.delete(source);
  if (![...held.values()].includes(note)) enqueueNote(note, 0);
  updateKeys();
}

function releaseAll() {
  for (const source of [...held.keys()]) release(source);
}

function requestPanic(text = "All sound off requested.") {
  if (!connected || !status.virtual_midi) return;
  held.clear();
  notes.length = 0;
  panicPending = true;
  updateKeys();
  updateAvailability();
  message(text);
  pump();
}

// One outstanding request at a time. Note transitions and panic take
// priority over coalesced parameter updates and state polling. Never
// automatically retry an ambiguous note-on/parameter POST.
async function pump() {
  if (!connected || busy) return;
  const current = generation;
  busy = true;
  let operation = "poll";
  try {
    if (panicPending) {
      operation = "panic";
      await request(base + "/panic", "POST");
      panicPending = false;
      uncertain = false;
      message("All sound off queued.");
      updateAvailability();
    } else if (uncertain) {
      // Read state, but no new writes until explicit recovery.
      if (performance.now() - lastPoll >= 100) {
        showState(await request(base + "/state"));
        lastPoll = performance.now();
      }
    } else if (notes.length) {
      operation = "note";
      const n = notes.shift();
      await request(base + "/notes/" + n.note + "?velocity=" + n.velocity, "POST");
    } else if (pending.size) {
      operation = "parameter";
      const [id, value] = pending.entries().next().value;
      pending.delete(id);
      // Fixed decimal avoids '+' in scientific notation; 17-digit precision
      // is unnecessary for the normalized slider's 1001 positions.
      const number = value.toFixed(12);
      await request(base + "/parameters/" + id + "?value=" + number, "POST");
      const item = controls.get(id);
      if (item && !pending.has(id)) {
        item.awaiting = Number(number);
        item.sentAt = performance.now();
      }
    } else if (performance.now() - lastPoll >= 100) {
      showState(await request(base + "/state"));
      lastPoll = performance.now();
    }
  } catch (error) {
    notes.length = 0;
    pending.clear();
    held.clear();
    panicPending = false;
    for (const item of controls.values()) {
      item.awaiting = null;
      item.row.classList.remove("pending");
    }
    updateKeys();
    if (operation === "poll") {
      // A transport failure may have happened with a note held. Do not
      // claim silence; reconnect explicitly, then use panic if necessary.
      uncertain = true;
      setConnected(false);
      message("Connection lost: " + error.message +
        ". Reconnect and use All sound off if needed.", true);
    } else {
      uncertain = true;
      updateAvailability();
      message("Command not confirmed: " + error.message +
        ". Check state; recover with All sound off or reconnect.", true);
    }
  } finally {
    busy = false;
    if (generation === current && connected &&
        (panicPending || (!uncertain && (notes.length || pending.size)))) {
      setTimeout(pump, 0);
    }
  }
}

$("connect").addEventListener("submit", async event => {
  event.preventDefault();
  if (busy) return;
  const supplied = $("token").value.trim();
  if (!/^[A-Za-z0-9_-]{32,128}$/.test(supplied)) {
    message("Enter a valid service token.", true);
    return;
  }
  if (connected && held.size) {
    message("Release held keys before reconnecting.", true);
    return;
  }
  if (connected && (notes.length || pending.size || panicPending)) {
    message("Wait for pending controls before reconnecting.", true);
    return;
  }
  generation++;
  setConnected(false);
  busy = true;
  token = supplied;
  $("token").value = "";
  $("connect-button").disabled = true;
  try {
    const next = await request("/v1/status");
    if (next.api_version !== 1 || !next.running) throw new Error("Incompatible service");
    const registry = await request("/v1/instruments");
    const instrument = registry.instruments.find(i => i.id === 1);
    if (!instrument || instrument.kind !== "subtractive_synth")
      throw new Error("Expected subtractive synth not found");
    const schema = await request(base + "/parameters");
    status = next;
    buildControls(schema.parameters);
    $("instrument").textContent = (registry.instruments.length > 1 ?
      "1 / " + registry.instruments.length + " · " : "") + instrument.voices + " voices";
    $("backend").textContent = status.backend + " · " + status.rate + " Hz";
    notes.length = 0;
    pending.clear();
    held.clear();
    panicPending = false;
    const state = await request(base + "/state");
    // A previous connection failure leaves virtual notes uncertain until
    // the user explicitly panics. Physical mode has no virtual note writes.
    uncertain = uncertain && status.virtual_midi;
    showState(state);
    lastPoll = performance.now();
    setConnected(true);
    message(uncertain ? "Reconnected. Use All sound off to recover." :
      "Connected. Parameter values are confirmed by the DSP snapshot.");
  } catch (error) {
    token = "";
    message("Connection failed: " + error.message, true);
  } finally {
    busy = false;
    $("connect-button").disabled = false;
  }
});

const computer = new Map([...("awsedftgyhujk")].map((key, index) => [key, 60 + index]));
window.addEventListener("keydown", event => {
  if (event.repeat || event.ctrlKey || event.metaKey || event.altKey ||
      event.target.closest("input,textarea,select") || !connected ||
      !status.virtual_midi || uncertain || panicPending) return;
  const name = event.key.toLowerCase();
  if (!computer.has(name)) return;
  event.preventDefault();
  press("computer-" + event.code, computer.get(name));
});
window.addEventListener("keyup", event => release("computer-" + event.code));
window.addEventListener("blur", releaseAll);
document.addEventListener("visibilitychange", () => {
  if (document.hidden) releaseAll();
});
// Navigation/tab crash cannot guarantee delivery. No hidden retry or
// automatic global panic affecting other clients.
$("panic").addEventListener("click", () => requestPanic());
$("velocity").addEventListener("input", () => {
  $("velocity-value").textContent = $("velocity").value;
});
buildKeyboard();
setConnected(false);
setInterval(pump, 40);
