/* GRAFITE local synth controller. No external runtime dependencies. */
"use strict";

const $ = id => document.getElementById(id);
const resourcePath = id => "/v1/instruments/" + id;
let instruments = [];
let instrument = null;
let switchTarget = null;
const controls = new Map();
const keys = new Map();
const held = new Map(); // input source -> MIDI note
const pending = new Map(); // latest unsent qualified parameter per ID
const notes = []; // ordered note transitions, never coalesced
let token = "";
let status = null;
let connected = false;
let busy = false;
let panicPending = null; // destination ID; 0 means explicit global panic
let panicSent = false;
let panicStarted = 0;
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
  const ready = connected && switchTarget === null && !uncertain && panicPending === null;
  const virtual = ready && instrument.virtual_midi;
  for (const key of keys.values()) key.disabled = !virtual;
  for (const item of controls.values()) {
    item.slider.disabled = !ready || !instrument.parameter_control;
  }
  $("instrument-select").disabled = !ready || instruments.length < 2;
  $("panic").disabled = !connected || switchTarget !== null ||
    !instrument.panic_control || panicPending !== null;
  $("panic-all").disabled = !connected || switchTarget !== null ||
    !status.global_panic || instruments.length < 2 || panicPending !== null;
  $("velocity").disabled = !virtual;
  $("midi-mode").textContent = !connected ? "Connect to enable the keyboard." :
    switchTarget !== null ? "Finishing controls for instrument " + instrument.id + "…" :
    uncertain ? "Instrument " + instrument.id + " state uncertain. " +
      (instrument.panic_control ? "Use All sound off to recover." : "Reconnect to recover.") :
    !instrument.virtual_midi ?
      (instrument.parameter_control ? "Physical MIDI · channel " + instrument.channel :
        "Demo owns the MIDI input.") + " Keyboard monitors notes." :
    "Virtual MIDI · channel " + instrument.channel;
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
      if (!connected || uncertain || switchTarget !== null || panicPending !== null ||
          !instrument.parameter_control || controls.get(p.id) !== item) return;
      const value = scale(p, Number(slider.value));
      pending.set(p.id, { instrumentId: instrument.id, value });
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
    " · CC updates: " + state.mapped_cc + " · Snapshot: " + state.sequence +
    " · Panic batches: " + (state.panic_batches || 0) +
    " · Cancelled MIDI: " + (state.panic_discarded_midi || 0);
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

const keyboardFirst = 48, keyboardLast = 84;
const isBlack = note => [1, 3, 6, 8, 10].includes(note % 12);

// Physical QWERTY positions (including Italian QWERTY). Two adjacent
// chromatic rows, no ambiguous duplicate note bindings.
const computerRows = [
  { first: 60, codes: ["KeyZ", "KeyS", "KeyX", "KeyD", "KeyC", "KeyV",
    "KeyG", "KeyB", "KeyH", "KeyN", "KeyJ", "KeyM"] },
  { first: 72, codes: ["KeyQ", "Digit2", "KeyW", "Digit3", "KeyE", "KeyR",
    "Digit5", "KeyT", "Digit6", "KeyY", "Digit7", "KeyU", "KeyI"] }
];
const computer = new Map();
const shortcuts = new Map();
for (const row of computerRows) {
  row.codes.forEach((code, index) => {
    const note = row.first + index;
    computer.set(code, note);
    shortcuts.set(note, code.replace(/^(Key|Digit)/, ""));
  });
}

function buildKeyboard() {
  const count = Array.from({ length: keyboardLast - keyboardFirst + 1 },
    (_, i) => keyboardFirst + i).filter(note => !isBlack(note)).length;
  let whiteIndex = 0;
  for (let note = keyboardFirst; note <= keyboardLast; ++note) {
    const key = document.createElement("button");
    key.type = "button";
    const black = isBlack(note);
    key.className = "key" + (black ? " black" : "");
    if (black) {
      // Center the black key on the seam between adjacent white keys.
      // Its absolute position cannot change the white-key flex layout.
      key.style.left = (100 * whiteIndex / count) + "%";
      key.style.width = (100 * 0.60 / count) + "%";
    } else {
      whiteIndex++;
      key.textContent = pitch(note);
    }
    const shortcut = shortcuts.get(note);
    key.setAttribute("aria-label", pitch(note) +
      (shortcut ? " (computer key " + shortcut + ")" : ""));
    if (shortcut) {
      const hint = document.createElement("kbd");
      hint.className = "key-shortcut";
      hint.textContent = shortcut;
      hint.setAttribute("aria-hidden", "true");
      key.append(hint);
    }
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
  notes.push({ instrumentId: instrument.id, note, velocity });
  pump();
}

function press(source, note) {
  if (!connected || !instrument.virtual_midi || uncertain ||
      switchTarget !== null || panicPending !== null || held.has(source)) return;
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

function requestPanic(text = "All sound off requested.", all = false) {
  if (!connected || switchTarget !== null || panicPending !== null ||
      (all ? !status.global_panic : !instrument.panic_control)) return;
  held.clear();
  notes.length = 0;
  panicPending = all ? 0 : instrument.id;
  panicSent = false;
  updateKeys();
  updateAvailability();
  message(text);
  pump();
}

function populateSelector() {
  const selector = $("instrument-select");
  selector.replaceChildren();
  for (const resource of instruments) {
    const option = document.createElement("option");
    option.value = String(resource.id);
    option.textContent = resource.name + (resource.virtual_midi ? " · Virtual MIDI" :
      resource.parameter_control ? " · Physical MIDI" : " · Demo");
    selector.append(option);
  }
  selector.value = String(instrument.id);
}

// Fetch both documents before committing the new selection. A failed
// read leaves the previous instrument and its controls intact.
async function loadInstrument(resource) {
  const path = resourcePath(resource.id);
  const schema = await request(path + "/parameters");
  const state = await request(path + "/state");
  instrument = resource;
  lastState = null;
  buildControls(schema.parameters);
  $("instrument").textContent = resource.name + " · " + resource.voices + " voices";
  $("instrument-select").value = String(resource.id);
  showState(state);
  lastPoll = performance.now();
}

function selectInstrument(id) {
  if (!connected || uncertain || switchTarget !== null || panicPending !== null) {
    if (instrument) $("instrument-select").value = String(instrument.id);
    return;
  }
  const target = instruments.find(resource => resource.id === id);
  if (!target || target.id === instrument.id) {
    $("instrument-select").value = String(instrument.id);
    return;
  }
  switchTarget = target;
  $("instrument-select").value = String(instrument.id);
  // Preserve all queued transitions. Reserve a bounded extra release
  // batch (at most the 37 distinct keyboard notes) during switching;
  // never turn a selection into an implicit panic on queue overflow.
  for (const note of new Set(held.values())) {
    notes.push({ instrumentId: instrument.id, note, velocity: 0 });
  }
  held.clear();
  updateKeys();
  updateAvailability();
  message("Switching from instrument " + instrument.id + " to " + target.id + "…");
  pump();
}

$("instrument-select").addEventListener("change", event => {
  selectInstrument(Number(event.target.value));
});

// One outstanding request at a time. Note transitions and panic take
// priority over coalesced parameter updates and state polling. Never
// automatically retry an ambiguous note-on/parameter POST.
async function pump() {
  if (!connected || busy) return;
  const current = generation;
  busy = true;
  let operation = "poll";
  const base = resourcePath(instrument.id);
  try {
    if (panicPending !== null) {
      operation = "panic";
      if (!panicSent) {
        await request(panicPending === 0 ? "/v1/panic" :
          resourcePath(panicPending) + "/panic", "POST");
        panicSent = true;
        panicStarted = performance.now();
      }
      const globalPending = panicPending === 0 &&
        (await request("/v1/status")).panic_pending;
      const snapshot = await request(base + "/state");
      showState(snapshot);
      lastPoll = performance.now();
      if (globalPending || snapshot.panic_pending) {
        if (performance.now() - panicStarted > 2500)
          throw new Error("Panic acknowledgement timed out");
        return; // keep input disabled; never repeat the POST
      }
      const all = panicPending === 0;
      panicPending = null;
      panicSent = false;
      uncertain = false;
      message(all ? "Global panic applied." : "Instrument panic applied.");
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
      await request(resourcePath(n.instrumentId) + "/notes/" + n.note +
        "?velocity=" + n.velocity, "POST");
    } else if (pending.size) {
      operation = "parameter";
      const [id, command] = pending.entries().next().value;
      pending.delete(id);
      // Fixed decimal avoids '+' in scientific notation; 17-digit precision
      // is unnecessary for the normalized slider's 1001 positions.
      const number = command.value.toFixed(12);
      await request(resourcePath(command.instrumentId) + "/parameters/" + id +
        "?value=" + number, "POST");
      const item = controls.get(id);
      if (item && !pending.has(id)) {
        item.awaiting = Number(number);
        item.sentAt = performance.now();
      }
    } else if (switchTarget !== null) {
      operation = "switch";
      await loadInstrument(switchTarget);
      switchTarget = null;
      updateAvailability();
      message("Selected instrument " + instrument.id + ".");
    } else if (performance.now() - lastPoll >= 100) {
      showState(await request(base + "/state"));
      lastPoll = performance.now();
    }
  } catch (error) {
    if (operation === "switch") {
      switchTarget = null;
      $("instrument-select").value = String(instrument.id);
      updateAvailability();
      message("Selection failed: " + error.message +
        ". Remaining on instrument " + instrument.id + ".", true);
      return;
    }
    switchTarget = null;
    $("instrument-select").value = String(instrument.id);
    notes.length = 0;
    pending.clear();
    held.clear();
    // An explicitly requested emergency may be waiting behind a failed
    // normal command. Send that emergency once; never retry the failed
    // command or an ambiguously delivered emergency POST.
    const queuedEmergency = operation !== "panic" &&
      panicPending !== null && !panicSent;
    if (!queuedEmergency) {
      panicPending = null;
      panicSent = false;
    }
    for (const item of controls.values()) {
      item.awaiting = null;
      item.row.classList.remove("pending");
    }
    updateKeys();
    if (queuedEmergency) {
      uncertain = true;
      updateAvailability();
      message("Previous command not confirmed; executing requested panic.", true);
    } else if (operation === "poll") {
      // A transport failure may have happened with a note held. Do not
      // claim silence; reconnect explicitly, then use panic if necessary.
      uncertain = true;
      setConnected(false);
      message("Connection lost on instrument " + instrument.id + ": " + error.message +
        ". Reconnect and use All sound off if needed.", true);
    } else {
      uncertain = true;
      updateAvailability();
      message("Command not confirmed on instrument " + instrument.id + ": " + error.message +
        ". Check state; recover with All sound off or reconnect.", true);
    }
  } finally {
    busy = false;
    if (generation === current && connected &&
        (panicPending !== null ||
          (!uncertain && (notes.length || pending.size || switchTarget !== null)))) {
      setTimeout(pump, panicPending !== null && panicSent ? 40 : 0);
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
  if (connected && (notes.length || pending.size || panicPending !== null ||
      switchTarget !== null)) {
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
    const available = registry.instruments.filter(i => i.kind === "subtractive_synth");
    const previous = instrument;
    const resource = available.find(i => i.id === (previous ? previous.id : 1));
    if (uncertain && previous && (!resource ||
        (previous.virtual_midi && !resource.virtual_midi))) {
      throw new Error("Cannot recover uncertain instrument " + previous.id +
        "; verify service restart before reloading the page");
    }
    const selected = resource || available[0];
    if (!selected) throw new Error("Expected subtractive synth not found");
    status = next;
    notes.length = 0;
    pending.clear();
    held.clear();
    panicPending = null;
    panicSent = false;
    switchTarget = null;
    await loadInstrument(selected);
    instruments = available;
    populateSelector();
    $("backend").textContent = status.backend + " · " + status.rate + " Hz";
    // Reconnect to the same uncertain resource; never clear uncertain
    // notes merely by selecting another instrument.
    uncertain = uncertain && selected.panic_control;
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

window.addEventListener("keydown", event => {
  if (event.repeat || event.ctrlKey || event.metaKey || event.altKey ||
      event.target.closest?.("input,textarea,select,[contenteditable]") ||
      !connected || !instrument.virtual_midi || uncertain ||
      switchTarget !== null || panicPending !== null ||
      !computer.has(event.code)) return;
  event.preventDefault();
  press("computer-" + event.code, computer.get(event.code));
});
window.addEventListener("keyup", event => {
  // Release even if focus or modifier state changed since keydown.
  const source = "computer-" + event.code;
  if (held.has(source)) {
    event.preventDefault();
    release(source);
  }
});
window.addEventListener("blur", releaseAll);
document.addEventListener("visibilitychange", () => {
  if (document.hidden) releaseAll();
});
// Navigation/tab crash cannot guarantee delivery. No hidden retry or
// automatic global panic affecting other clients.
$("panic").addEventListener("click", () => requestPanic());
$("panic-all").addEventListener("click", () =>
  requestPanic("Global panic requested.", true));
$("velocity").addEventListener("input", () => {
  $("velocity-value").textContent = $("velocity").value;
});
buildKeyboard();
setConnected(false);
setInterval(pump, 40);
