"use strict";

// Bounded local UI intent; this is not the daemon command stream.
class CommandQueue {
  constructor() { this.items = []; }
  add(action, args = []) {
    const last = this.items.at(-1);
    if (action === "set" && last?.action === "set" && last.args[0] === args[0]) {
      this.items[this.items.length - 1] = {action, args};
      return true;
    }
    if (this.items.length >= (action === "set" ? 64 : 128)) return false;
    this.items.push({action, args});
    return true;
  }
  shift() { return this.items.shift(); }
  clear() { this.items.length = 0; }
}

// Each source holds one note. Overlapping mouse/computer sources do not
// inadvertently release each other. Shared daemon MIDI is not scoped.
class KeyboardState {
  constructor(send) { this.send = send; this.sources = new Map(); }
  press(source, note) {
    if (this.sources.has(source)) return;
    if (![...this.sources.values()].includes(note) && !this.send("note_on", [note])) return;
    this.sources.set(source, note);
  }
  release(source) {
    if (!this.sources.has(source)) return;
    const note = this.sources.get(source);
    this.sources.delete(source);
    if (![...this.sources.values()].includes(note)) this.send("note_off", [note]);
  }
  releaseAll() { for (const source of [...this.sources.keys()]) this.release(source); }
  clear() { this.sources.clear(); }
}

function sectionFor(name) {
  if (/^osc[123]\.(level|enabled)$/.test(name) ||
      /^(noise|external|feedback)\./.test(name)) return "Mixer & feedback";
  if (name.includes(".modulation_") || name.startsWith("modulation.")) return "Modulation";
  if (/^osc[123]\./.test(name)) return "Oscillator " + name[3];
  if (name.startsWith("filter_env.")) return "Filter contour";
  if (name.startsWith("amp_env.") || name.startsWith("contour.")) return "Amplitude & release";
  if (name.startsWith("filter.")) return "Ladder filter";
  return "Articulation & master";
}

// Layout and scales are presentation only. The controller catalogue
// remains the authority for control names, units, bounds and choices.
const SECTIONS = [
  ["Oscillator 1", "sources"], ["Oscillator 2", "sources"],
  ["Oscillator 3", "sources"], ["Mixer & feedback", "mixer"],
  ["Ladder filter", "shape"], ["Filter contour", "shape"],
  ["Amplitude & release", "shape"], ["Modulation", "play"],
  ["Articulation & master", "play"],
];

const MIXER_NAMES = [
  ["osc1", "Oscillator 1"], ["osc2", "Oscillator 2"],
  ["osc3", "Oscillator 3"], ["noise", "Noise"],
  ["external", "External input"], ["feedback", "Delayed feedback"],
];

function presentationFor(name) {
  const section = sectionFor(name);
  if (name === "master.gain") return {section: "master", label: "Master output"};
  const [prefix, key] = name.split(".");
  if (section === "Mixer & feedback") {
    return {section, mixer: prefix,
      label: {level: "Level", enabled: "Enable", color: "Color"}[key]};
  }
  if (name.includes(".modulation_")) {
    const source = prefix === "filter" ? "Filter" : "OSC " + prefix[3];
    return {section, label: source + (key.endsWith("depth") ? " depth" : " enable")};
  }
  const labels = {
    tune: prefix === "master" ? "Master fine tune" : "Coarse tune",
    fine: "Fine tune", waveform: "Waveform", range: "Octave range",
    frequency_mode: "Pitch mode", frequency: "Fixed frequency",
    frequency_range: "Frequency range", mix: "OSC3 / noise mix",
    cutoff: "Cutoff", resonance: "Resonance", drive: "Drive",
    contour: "Contour amount", keyboard_tracking: "Key tracking",
    glide: "Glide", priority: "Note priority", glide_mode: "Glide mode",
    retrigger: "Retrigger", release_mode: "Release mode",
    attack: "Attack", decay: "Decay", sustain: "Sustain", release: "Release",
  };
  return {section, label: labels[key] || key.replaceAll("_", " ")};
}

function unitLabel(unit) {
  return ({percent: "%", resonance_percent: "%", ratio: "×",
    semitones: "st", semitones_cv: "st CV", cent: "ct", octaves: "oct"})[unit] || unit;
}

function choiceLabel(name, choice) {
  if (/^osc[123]\.range$/.test(name)) {
    const feet = {down_3: "64′", down_2: "32′", down_1: "16′",
      unison: "8′", up_1: "4′", up_2: "2′"};
    if (feet[choice]) return feet[choice];
  }
  const text = choice.replaceAll("_", " ");
  return text[0].toUpperCase() + text.slice(1);
}

function sliderValue(spec, position) {
  const t = Math.max(0, Math.min(1, position / 1000));
  if (t === 0) return spec.minimum;
  if (t === 1) return spec.maximum;
  if (spec.unit === "Hz" && spec.minimum > 0)
    return spec.minimum * Math.pow(spec.maximum / spec.minimum, t);
  // A cubic time scale gives fine control of short attacks/releases
  // while retaining a real zero and the full musical range.
  const fraction = spec.unit === "s" ? t ** 3 : t;
  return spec.minimum + (spec.maximum - spec.minimum) * fraction;
}

function sliderPosition(spec, value) {
  const x = Math.max(spec.minimum, Math.min(spec.maximum, value));
  if (spec.unit === "Hz" && spec.minimum > 0)
    return 1000 * Math.log(x / spec.minimum) / Math.log(spec.maximum / spec.minimum);
  const fraction = (x - spec.minimum) / (spec.maximum - spec.minimum);
  return 1000 * (spec.unit === "s" ? Math.cbrt(fraction) : fraction);
}

function observationKind(spec, value, pending, connected) {
  if (!connected) return "disconnected";
  if (!value) return "unavailable";
  if (pending) return "pending";
  const a = value.requested_raw, b = value.applied_raw;
  if (!Number.isFinite(a) || !Number.isFinite(b)) return "unavailable";
  const inRange = x => spec.choices.length ? spec.choices.includes(x) :
    Number.isFinite(x) && x >= spec.minimum && x <= spec.maximum;
  if (!inRange(value.requested) || !inRange(value.applied)) return "outside";
  return Math.abs(a - b) <= Math.max(1e-9, 1e-7 * Math.max(Math.abs(a), Math.abs(b)))
    ? "settled" : "different";
}

function describePatch(patch) {
  if (!patch) return "";
  const admissions = ["pending","running","admitted","rejected","cancelled","indeterminate"];
  return patch.status + (patch.label ? " · " + patch.label : "") +
    (admissions.includes(patch.status)
      ? " · " + patch.admitted + "/" + patch.total + " scalar admissions" : "") +
    (patch.current && patch.status !== "admitted" ? " · " + patch.current : "") +
    (patch.error ? " · " + patch.error : "") +
    (patch.status === "admitted" ? " · Check requested/applied observations" : "") +
    (patch.status === "captured" ? " · Applied frame " + patch.frame : "");
}

function previewPatch(content) {
  const p = JSON.parse(content);
  if (p.format !== "grafite.subtractive.patch" || p.schema_version !== 1 ||
      typeof p.label !== "string" || !Number.isFinite(p.controls?.["master.gain"]))
    throw new Error("Expected subtractive application patch");
  return p.label + " · master " + p.controls["master.gain"];
}

if (typeof module !== "undefined" && module.exports) {
  module.exports = {CommandQueue, KeyboardState, sectionFor, presentationFor,
    unitLabel, choiceLabel, sliderValue, sliderPosition, observationKind,
    describePatch, previewPatch};
} else {
  start();
}

function start() {
  const $ = id => document.getElementById(id);
  const token = location.hash.slice(1);
  const tab = Array.from(crypto.getRandomValues(new Uint8Array(16)),
    b => b.toString(16).padStart(2, "0")).join("");
  const queue = new CommandQueue();
  const elements = new Map();
  const keys = new Map();
  const mapping = ["a","w","s","e","d","f","t","g","y","h","u","j","k","o","l","p",";"];
  const noteNames = ["C","C♯","D","D♯","E","F","F♯","G","G♯","A","A♯","B"];
  let attached = false, pumping = false, state = null, localNotice = "";
  let inFlight = null;
  let previousInstances = "", previousMode = "";
  let factoryCatalog = [], importedText = null;
  let importedDescription = "";
  const keyboard = new KeyboardState(send);
  const validToken = /^[a-f0-9]{64}$/.test(token);
  const canPlay = () => attached && state?.mode === "connected" && state.playback?.midi_writable;
  const connected = () => attached && state?.mode === "connected";

  function element(tag, text, className) {
    const el = document.createElement(tag);
    if (text !== undefined) el.textContent = text;
    if (className) el.className = className;
    return el;
  }

  function showView(name) {
    for (const button of document.querySelectorAll("[data-view]")) {
      const active = name === button.dataset.view;
      button.setAttribute("aria-pressed", String(active));
      $("view-" + button.dataset.view).hidden = !active;
    }
    $("workspace").scrollTop = 0;
  }

  function buildControls(specs) {
    for (const id of ["source-modules", "mixer-modules", "shape-modules", "play-modules", "master-control"])
      $(id).replaceChildren();
    elements.clear();
    const groups = new Map(), mixers = new Map();
    for (const [name, view] of SECTIONS) {
      const section = element("section", undefined, "module");
      section.dataset.section = name;
      section.append(element("h3", name === "Articulation & master" ? "Articulation & tuning" : name));
      $({sources:"source-modules", mixer:"mixer-modules", shape:"shape-modules", play:"play-modules"}[view]).append(section);
      if (name === "Mixer & feedback") {
        const grid = element("div", undefined, "mixer-grid");
        for (const [prefix, title] of MIXER_NAMES) {
          const field = element("fieldset", undefined, "mixer-source");
          const controls = element("div", undefined, "control-grid");
          field.append(element("legend", title), controls);
          grid.append(field);
          mixers.set(prefix, controls);
        }
        section.append(grid);
      } else {
        const grid = element("div", undefined, "control-grid");
        section.append(grid);
        groups.set(name, grid);
      }
    }
    for (const spec of specs) {
      const placement = presentationFor(spec.name);
      const row = element("div", undefined, "control");
      row.dataset.control = spec.name;
      const label = element("label", placement.label);
      const id = "control-" + spec.name;
      label.htmlFor = id;
      const observation = element("span", "No observation", "observed");
      observation.id = id + "-observation";
      let input, slider = null;
      if (spec.choices.length) {
        input = element("select");
        input.append(new Option("—", ""));
        for (const choice of spec.choices) input.append(new Option(choiceLabel(spec.name, choice), choice));
        input.addEventListener("change", () => { if (input.value) send("set", [spec.name, input.value]); });
      } else {
        row.classList.add("numeric");
        input = element("input");
        input.type = "number"; input.min = spec.minimum; input.max = spec.maximum; input.step = "any";
        input.setAttribute("aria-label", placement.label + " (" + spec.name + ", " + unitLabel(spec.unit) + ")");
        slider = element("input");
        slider.type = "range"; slider.min = "0"; slider.max = "1000"; slider.step = "1";
        slider.setAttribute("aria-label", placement.label + " (" + spec.name + ") slider");
        slider.setAttribute("aria-describedby", observation.id);
        slider.addEventListener("input", () => {
          const value = Number(sliderValue(spec, Number(slider.value)).toPrecision(7));
          input.value = String(value);
          slider.setAttribute("aria-valuetext", value + " " + unitLabel(spec.unit));
          send("set", [spec.name, value]);
        });
        input.addEventListener("change", () => {
          if (input.value && input.checkValidity() && Number.isFinite(input.valueAsNumber)) {
            slider.value = String(sliderPosition(spec, input.valueAsNumber));
            slider.setAttribute("aria-valuetext", input.value + " " + unitLabel(spec.unit));
            send("set", [spec.name, input.valueAsNumber]);
          } else {
            localNotice = "Value outside the musical control range"; render();
          }
        });
      }
      input.id = id;
      input.setAttribute("aria-describedby", observation.id);
      if (spec.choices.length) input.setAttribute("aria-label", placement.label + " (" + spec.name + ")");
      row.append(label, input);
      if (slider) row.append(element("span", unitLabel(spec.unit), "unit"), slider);
      row.append(observation);
      const target = placement.section === "master" ? $("master-control") :
        placement.mixer ? mixers.get(placement.mixer) : groups.get(placement.section);
      target.append(row);
      elements.set(spec.name, {row, input, slider, observation, spec});
    }
  }

  function describe(value, raw) {
    if (value === null || value === undefined) return raw == null ? "—" : "raw " + raw;
    return typeof value === "number" ? Number(value.toPrecision(6)).toString() : value;
  }

  function render() {
    const mode = attached ? state?.mode || "attaching" : "not attached";
    $("status").textContent = mode + (state?.playback && attached ? " · " + state.playback.status.backend : "");
    $("status").dataset.mode = mode;
    if (mode !== previousMode) {
      if (mode === "connected") $("connection-details").open = false;
      if (["not attached", "fault", "disconnected"].includes(mode))
        $("connection-details").open = true;
    }
    previousMode = mode;
    $("generation").textContent = attached && state?.generation ? "Generation " + state.generation : "";
    const mute = state?.playback?.status.host_mute;
    const receipt = state?.receipt;
    $("activity").textContent = attached && state?.pending > 0
      ? "· " + state.pending + " pending" : "";
    $("queue").textContent = attached && state
      ? "Pending " + state.pending + " · " + (receipt ? receipt.action + " " + receipt.outcome + " #" + receipt.sequence : "No receipt") +
        (mute ? " · mute requested " + mute.requested_muted + ", completed " + mute.completed_muted : "") : "";
    $("notice").textContent = [localNotice, attached ? state?.notice : ""].filter(Boolean).join(" · ");
    const patch = state?.patch;
    $("patch-status").textContent = attached ? describePatch(patch) : "";
    $("patch-status").dataset.status = attached ? patch?.status || "" : "";
    $("factory-description").textContent =
      factoryCatalog.find(x => x.id === $("factory").value)?.description || "";
    $("file-description").textContent = importedDescription;
    $("factory").disabled = !connected();
    $("patch-file").disabled = !connected();
    $("patch-label").disabled = !connected();
    $("recall-factory").disabled = !connected() || !$("factory").value;
    $("recall-file").disabled = !connected() || importedText === null;
    $("capture").disabled = !connected() || !$("patch-label").value.trim();
    $("download").disabled = !connected() || patch?.status !== "captured" ||
      patch.generation !== state.generation;
    $("attach").disabled = attached || pumping || !validToken;
    const idle = attached && ["disconnected","fault"].includes(mode);
    $("discover").disabled = !idle;
    $("instances").disabled = !idle;
    $("connect").disabled = !idle || !$("instances").value;
    $("disconnect").disabled = !attached || ["disconnected","disconnecting"].includes(mode);
    const instances = attached ? state?.instances || [] : [];
    const serialized = JSON.stringify(instances);
    if (serialized !== previousInstances) {
      previousInstances = serialized;
      const selected = $("instances").value;
      $("instances").replaceChildren(new Option("Select daemon", ""));
      for (const item of instances) {
        $("instances").append(new Option(":" + item.port + " · " + item.instance.slice(0, 12) + " (PID " + item.pid + ")", item.instance));
      }
      if (instances.some(item => item.instance === selected)) $("instances").value = selected;
      $("connect").disabled = !idle || !$("instances").value;
    }
    const values = new Map();
    if (connected()) for (const page of state.pages) for (const v of page.values) {
      values.set(v.name, {...v, frame: page.applied_frame_end});
    }
    for (const [name, {row, input, slider, observation, spec}] of elements) {
      const value = values.get(name);
      input.disabled = !value;
      if (slider) slider.disabled = !value;
      const pending = inFlight?.action === "set" && inFlight.args[0] === name ||
        queue.items.some(cmd => cmd.action === "set" && cmd.args[0] === name);
      if (!pending && document.activeElement !== input && document.activeElement !== slider) {
        if (spec.choices.length) input.value = value?.requested ?? "";
        else {
          const x = value?.requested;
          input.value = typeof x === "number" ? describe(x) : "";
          if (typeof x === "number" && x >= spec.minimum && x <= spec.maximum) {
            slider.value = String(sliderPosition(spec, x));
            slider.setAttribute("aria-valuetext", describe(x) + " " + unitLabel(spec.unit));
          } else {
            slider.removeAttribute("aria-valuetext");
          }
        }
      }
      const kind = observationKind(spec, value, pending, connected());
      row.dataset.observation = kind;
      const prefix = {pending: "Pending · ", outside: "Outside musical range · ",
        different: "Requested/applied differ · ", unavailable: "Unavailable · "}[kind] || "";
      observation.textContent = prefix + (value ?
        "Requested " + describe(value.requested, value.requested_raw) +
        " · Applied " + describe(value.applied, value.applied_raw) +
        " · " + spec.unit + " · frame " + value.frame : "No observation");
    }
    $("midi-source").textContent = canPlay() ? "Shared MIDI · " + state.playback.midi_source :
      "Virtual MIDI unavailable";
    for (const action of ["bend","center-bend","modulation_wheel","sustain","all_notes_off","kill"])
      $(action).disabled = !canPlay();
    $("mute").disabled = $("unmute").disabled = !connected() || !state.playback.mute_supported;
    if (!canPlay()) keyboard.clear();
    for (const [note, key] of keys) {
      key.disabled = !canPlay();
      key.classList.toggle("held", [...keyboard.sources.values()].includes(note));
      key.setAttribute("aria-pressed", String(key.classList.contains("held")));
    }
  }

  async function api(action, args = [], keepalive = false) {
    const controller = new AbortController();
    const timer = setTimeout(() => controller.abort(), 4000);
    try {
      const response = await fetch("/api", {method:"POST",
        headers:{"Content-Type":"application/json","X-Grafite-Panel":token},
        body: JSON.stringify({tab, action, args}), credentials:"omit",
        signal: controller.signal, keepalive});
      const data = await response.json();
      if (!response.ok) return {error:data.error || "Request denied"};
      return data;
    } finally { clearTimeout(timer); }
  }

  function lose(message) {
    attached = false; queue.clear(); keyboard.clear(); state = null;
    localNotice = message + " · No replay. Attach explicitly to reconnect.";
    render();
  }

  function detach() {
    // On a network failure or rejected release, the lease timeout provides
    // a second cleanup path. Never retry a mutation of unknown outcome.
    if (attached) api("detach", [], true).catch(() => {});
    lose("Panel detached; note delivery may be unresolved");
  }

  async function pump() {
    if (pumping) return;
    pumping = true;
    try {
      while (queue.items.length) {
        inFlight = queue.shift();
        const {action, args} = inFlight;
        const data = await api(action, args);
        if (data.error) {
          localNotice = data.error;
          if (action === "note_off" || action === "snapshot" || action === "attach") {
            if (action === "note_off") detach(); else lose(data.error);
            break;
          }
          if (action === "note_on") {
            for (const [source, note] of keyboard.sources) if (note === args[0]) keyboard.sources.delete(source);
          }
        } else {
          if (data.controls) buildControls(data.controls);
          if (data.factories) {
            factoryCatalog = data.factories;
            $("factory").replaceChildren(new Option("Select patch", ""));
            for (const p of factoryCatalog) $("factory").append(new Option(p.label, p.id));
          }
          state = data.state;
          if (action === "attach") attached = true;
        }
        inFlight = null;
        render();
      }
    } catch (error) {
      detach();
      localNotice = "Browser connection lost; no command replay";
    } finally {
      inFlight = null; pumping = false; render();
    }
  }

  function send(action, args = []) {
    if (!attached && action !== "attach") return false;
    if (!queue.add(action, args)) {
      localNotice = "Browser queue full; command not sent";
      if (action === "note_off") detach();
      render();
      return false;
    }
    void pump();
    return true;
  }

  for (const button of document.querySelectorAll("[data-view]"))
    button.onclick = () => showView(button.dataset.view);
  $("show-observations").onchange = () => {
    document.body.classList.toggle("show-observations", $("show-observations").checked);
  };

  $("attach").onclick = () => { localNotice = ""; send("attach"); };
  $("discover").onclick = () => { localNotice = ""; send("discover"); };
  $("instances").onchange = render;
  $("connect").onclick = () => { localNotice = ""; send("connect", [$("instances").value]); };
  $("disconnect").onclick = () => {
    queue.clear(); keyboard.clear(); send("disconnect"); render();
  };
  for (const action of ["bend","modulation_wheel"]) {
    $(action).onchange = () => send(action, [Number($(action).value)]);
  }
  $("center-bend").onclick = () => {
    $("bend").value = "8192"; send("bend", [8192]);
  };
  $("sustain").onchange = () => send("sustain", [$("sustain").checked]);
  for (const action of ["all_notes_off", "kill"]) $(action).onclick = () => {
    send(action); render();
  };
  $("factory").onchange = render;
  $("patch-label").oninput = render;
  $("patch-file").onchange = async () => {
    importedText = null;
    importedDescription = "";
    const file = $("patch-file").files[0];
    render();
    if (!file) return;
    try {
      if (file.size > 8192) throw new Error("Patch file too large");
      const content = await file.text();
      if ($("patch-file").files[0] !== file) return;
      importedDescription = previewPatch(content);
      importedText = content;
    } catch (error) {
      if ($("patch-file").files[0] !== file) return;
      importedDescription = error.message || "Cannot read patch";
    }
    render();
  };
  function recall(action, value) {
    if (!connected()) return;
    if (keyboard.sources.size) {
      localNotice = "Release panel-held keys before recall";
      render(); return;
    }
    localNotice = "";
    send(action, [state.generation, value]);
  }
  $("recall-factory").onclick = () => recall("factory", $("factory").value);
  $("recall-file").onclick = () => recall("recall", importedText);
  $("capture").onclick = () => {
    localNotice = ""; send("capture", [state.generation, $("patch-label").value.trim()]);
  };
  $("download").onclick = () => {
    const patch = state?.patch;
    if (!connected() || patch?.status !== "captured" || patch.generation !== state.generation) return;
    const url = URL.createObjectURL(new Blob([JSON.stringify(patch.data, null, 2) + "\n"],
      {type:"application/json"}));
    const a = element("a");
    a.href = url; a.download = "subtractive.patch.json";
    document.body.append(a); a.click(); a.remove();
    setTimeout(() => URL.revokeObjectURL(url), 1000);
  };
  $("mute").onclick = () => send("mute", [true]);
  $("unmute").onclick = () => send("mute", [false]);

  mapping.forEach((letter, i) => {
    const note = i + 60;
    const pitch = noteNames[note % 12] + (Math.floor(note / 12) - 1);
    const key = element("button", undefined, "key" + (pitch.includes("♯") ? " black" : ""));
    key.type = "button";
    key.append(element("span", pitch), element("small", letter.toUpperCase()));
    key.disabled = true;
    key.addEventListener("pointerdown", event => {
      if (!canPlay() || event.button !== 0) return;
      event.preventDefault();
      key.setPointerCapture(event.pointerId);
      keyboard.press("pointer:" + event.pointerId, note); render();
    });
    for (const event of ["pointerup","pointercancel","lostpointercapture"])
      key.addEventListener(event, e => { keyboard.release("pointer:" + e.pointerId); render(); });
    key.addEventListener("keydown", event => {
      if (!canPlay() || ![" ", "Enter"].includes(event.key)) return;
      event.preventDefault();
      if (!event.repeat) keyboard.press("focus:" + note, note);
      render();
    });
    key.addEventListener("keyup", event => {
      if (![" ", "Enter"].includes(event.key)) return;
      event.preventDefault();
      keyboard.release("focus:" + note); render();
    });
    key.addEventListener("blur", () => { keyboard.release("focus:" + note); render(); });
    keys.set(note, key); $("keyboard").append(key);
  });

  window.addEventListener("keydown", event => {
    const i = mapping.indexOf(event.key.toLowerCase());
    if (!canPlay() || i < 0 || event.ctrlKey || event.metaKey || event.altKey ||
        (["SELECT","TEXTAREA"].includes(event.target.tagName) ||
         (event.target.tagName === "INPUT" && !["range","checkbox"].includes(event.target.type))) ||
        event.target.isContentEditable) return;
    event.preventDefault();
    if (!event.repeat) keyboard.press("key:" + event.code, 60 + i);
    render();
  });
  window.addEventListener("keyup", event => { keyboard.release("key:" + event.code); render(); });
  const release = () => { keyboard.releaseAll(); render(); };
  window.addEventListener("blur", release);
  document.addEventListener("visibilitychange", () => { if (document.hidden) release(); });
  window.addEventListener("pagehide", () => {
    queue.clear();
    if (attached) api("detach", [], true).catch(() => {});
  });
  setInterval(() => { if (attached && !pumping && !queue.items.length) send("snapshot"); }, 350);
  if (!validToken) localNotice = "Use the full panel URL printed by the application.";
  render();
}
