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
  if (name === "osc3.frequency_range" && choice === "low") return "Low ÷64";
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
    (patch.skipped?.length ? " · " + patch.skipped.length + " unavailable skipped" : "") +
    (patch.preserved?.length ? " · " + patch.preserved.length + " retained" : "") +
    (patch.current && patch.status !== "admitted" ? " · " + patch.current : "") +
    (patch.error ? " · " + patch.error : "") +
    (patch.status === "admitted" ? " · Check requested/applied observations" : "") +
    (patch.status === "captured" ? " · Applied frame " + patch.frame : "");
}

function previewPatch(content) {
  const p = JSON.parse(content);
  if (p.format !== "grafite.subtractive.patch" || (p.schema_version !== 1 && !(p.schema_version === 2 && p.mode === "poly")) ||
      typeof p.label !== "string" || !Number.isFinite(p.controls?.["master.gain"]))
    throw new Error("Expected subtractive application patch");
  return p.label + (p.schema_version === 2 ? " · Poly" : "") + " · master " + p.controls["master.gain"];
}

function keyboardLayout(first) {
  if (!Number.isInteger(first) || first % 12 || first < 0 || first > 72)
    throw new RangeError("Four-octave keyboard start");
  const black = new Set([1, 3, 6, 8, 10]);
  let whites = 0;
  return Array.from({length: 49}, (_, i) => {
    const note = first + i, isBlack = black.has(note % 12);
    const seam = whites;
    if (!isBlack) whites++;
    return {note, black: isBlack, left: (seam - 0.3) / 29 * 100};
  });
}

function dragPosition(position, deltaY, fine) {
  return Math.max(0, Math.min(1000, position - deltaY * (fine ? 0.5 : 5)));
}

function displayValue(spec, value) { return spec.unit === "s" ? value * 1000 : value; }
function controllerValue(spec, value) { return spec.unit === "s" ? value / 1000 : value; }
function displayUnit(spec) { return spec.unit === "s" ? "ms" : unitLabel(spec.unit); }

// Continuous-time small-signal reference, not the nonlinear sampled ladder.
function ladderDb(frequency, cutoff, resonancePercent, drive) {
  if (![frequency, cutoff, resonancePercent, drive].every(Number.isFinite) ||
      frequency <= 0 || cutoff <= 0 || resonancePercent < 0 ||
      resonancePercent >= 400 / 6 || drive <= 0) return null;
  const r = frequency / cutoff, k = resonancePercent * 6 / 100;
  const re = 1 - 6 * r * r + r ** 4 + k;
  const im = 4 * r - 4 * r ** 3;
  return 20 * Math.log10(drive / Math.hypot(re, im));
}

// An illustrative gate-held interval, compressed stage widths for readability.
function envelopeShape(attack, decay, sustain, release, mode) {
  if (![attack, decay, sustain, release].every(Number.isFinite) ||
      Math.min(attack, decay, release) < 0 || sustain < 0 || sustain > 100 ||
      !["independent", "off", "decay"].includes(mode)) return null;
  const effective = mode === "off" ? 0.005 : mode === "decay" ? decay : release;
  const width = x => Math.log1p(x * 100);
  const a = width(attack), d = width(decay), r = width(effective);
  const hold = Math.max(1, (a + d + r) * 0.6);
  const total = a + d + r + hold;
  return [[0, 0], [a / total, 1], [(a + d) / total, sustain / 100],
    [(a + d + hold) / total, sustain / 100], [1, 0]];
}

if (typeof module !== "undefined" && module.exports) {
  module.exports = {CommandQueue, KeyboardState, sectionFor, presentationFor,
    unitLabel, choiceLabel, sliderValue, sliderPosition, observationKind,
    describePatch, previewPatch, keyboardLayout, dragPosition,
    displayValue, controllerValue, displayUnit, ladderDb, envelopeShape};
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
  let previousInstances = "", previousMode = "", previousGeneration = null;
  let factoryCatalog = [], defaults = {}, importedText = null;
  let firstNote = 36, keyboardVisible = true;
  let importedDescription = "";
  const keyboard = new KeyboardState(send);
  const validToken = /^[a-f0-9]{64}$/.test(token);
  const configuring = () => inFlight?.action === "configure" ||
    queue.items.some(cmd => cmd.action === "configure");
  const connected = () => attached && state?.mode === "connected" && !configuring();
  const canPlay = () => connected() && state.playback?.midi_writable;

  function element(tag, text, className) {
    const el = document.createElement(tag);
    if (text !== undefined) el.textContent = text;
    if (className) el.className = className;
    return el;
  }

  function setDial(widget, slider, position, valid = true) {
    const t = Math.max(0, Math.min(1000, position)) / 1000;
    widget.style.setProperty("--sweep", t * 270 + "deg");
    widget.style.setProperty("--angle", -135 + t * 270 + "deg");
    slider.style.setProperty("--level", t * 100 + "%");
    widget.dataset.valid = slider.dataset.valid = String(valid);
  }

  function wireKnob(slider, spec, onPosition, onDefault) {
    let drag = null;
    slider.addEventListener("pointerdown", event => {
      if (slider.disabled || event.button !== 0 || drag) return;
      event.preventDefault();
      slider.focus();
      slider.setPointerCapture(event.pointerId);
      drag = {id:event.pointerId, y:event.clientY, position:Number(slider.value)};
    });
    slider.addEventListener("pointermove", event => {
      if (!drag || drag.id !== event.pointerId || slider.disabled) return;
      drag.position = dragPosition(drag.position, event.clientY - drag.y, event.shiftKey);
      drag.y = event.clientY;
      onPosition(Math.round(drag.position));
    });
    for (const type of ["pointerup", "pointercancel", "lostpointercapture"])
      slider.addEventListener(type, event => {
        if (drag?.id === event.pointerId) drag = null;
      });
    slider.addEventListener("keydown", event => {
      if (slider.disabled || !["ArrowUp","ArrowRight","ArrowDown","ArrowLeft"].includes(event.key)) return;
      event.preventDefault();
      const direction = ["ArrowUp","ArrowRight"].includes(event.key) ? 1 : -1;
      onPosition(Math.max(0, Math.min(1000, Number(slider.value) + direction * (event.shiftKey ? 1 : 10))));
    });
    slider.addEventListener("dblclick", event => {
      event.preventDefault();
      if (!slider.disabled) onDefault();
    });
    slider.title = spec.name + " · drag vertically, Shift for fine, double-click factory default";
    return () => drag !== null;
  }

  function buildControls(specs) {
    const slots = new Map(Array.from(document.querySelectorAll("[data-slot]"),
      slot => [slot.dataset.slot, slot]));
    for (const slot of slots.values()) slot.replaceChildren();
    elements.clear();
    for (const spec of specs) {
      const placement = presentationFor(spec.name);
      const target = slots.get(spec.name);
      if (!target) { localNotice = "Unknown control layout: " + spec.name; continue; }
      const row = element("div", undefined, "control");
      row.dataset.control = spec.name;
      const label = element("label", placement.label);
      const id = "control-" + spec.name;
      label.htmlFor = id;
      const observation = element("span", "No observation", "observed");
      observation.id = id + "-observation";
      let input, slider = null, widget = null, radios = [], toggle = null, glyph = null;
      let dragging = () => false;
      if (spec.choices.length) {
        input = element("select");
        input.append(new Option("—", ""));
        for (const choice of spec.choices) input.append(new Option(choiceLabel(spec.name, choice), choice));
        input.addEventListener("change", () => { if (input.value) send("set", [spec.name, input.value]);
          if (glyph) drawWave(glyph, input.value);
          updateGraphs(); });
        row.append(label);
        if (spec.name.endsWith(".waveform")) {
          const face = element("div", undefined, "waveform-face");
          glyph = element("canvas");
          glyph.width = 50; glyph.height = 40;
          glyph.setAttribute("aria-hidden", "true");
          face.append(glyph, input); row.append(face);
        } else {
          row.append(input);
          // A single canonical select value, presented through native radios.
          input.hidden = true;
          if (spec.name.endsWith(".enabled") || spec.name.endsWith(".modulation_enabled")) {
            toggle = element("button", "—");
            toggle.type = "button";
            toggle.setAttribute("aria-label", placement.label + " (" + spec.name + ")");
            toggle.className = "enable-toggle";
            toggle.setAttribute("aria-describedby", observation.id);
            toggle.onclick = () => {
              if (toggle.disabled || !spec.choices.includes(input.value)) return;
              input.value = input.value === "on" ? "off" : "on";
              toggle.textContent = input.value.toUpperCase();
              toggle.setAttribute("aria-pressed", String(input.value === "on"));
              send("set", [spec.name, input.value]);
            };
            row.append(toggle);
          } else {
            const group = element("div", undefined, "segments");
            group.setAttribute("role", "group");
            group.setAttribute("aria-label", placement.label + " (" + spec.name + ")");
            for (const choice of spec.choices) {
              const segment = element("label", undefined, "segment");
              const radio = element("input");
              radio.type = "radio";
              radio.name = id;
              radio.value = choice;
              radio.setAttribute("aria-label", choiceLabel(spec.name, choice));
              radio.setAttribute("aria-describedby", observation.id);
              radio.addEventListener("change", () => {
                if (radio.checked) { input.value = choice; send("set", [spec.name, choice]); updateGraphs(); }
              });
              segment.append(radio, element("span", choiceLabel(spec.name, choice)));
              group.append(segment);
              radios.push(radio);
            }
            row.append(group);
          }
        }
      } else {
        row.classList.add("numeric");
        input = element("input");
        input.type = "number"; input.min = displayValue(spec, spec.minimum);
        input.max = displayValue(spec, spec.maximum); input.step = "any";
        input.setAttribute("aria-label", placement.label + " (" + spec.name + ", " + displayUnit(spec) + ")");
        slider = element("input");
        slider.type = "range"; slider.min = "0"; slider.max = "1000"; slider.step = "1";
        slider.setAttribute("aria-label", placement.label + " (" + spec.name + ")");
        slider.setAttribute("aria-describedby", observation.id);
        const fader = spec.name.endsWith(".level");
        widget = element("div", undefined, fader ? "fader" : "knob");
        widget.append(slider);
        function point(position) {
          if (slider.disabled) return;
          const previous = Number(slider.value);
          slider.value = String(position);
          if (Number(slider.value) === previous && slider.dataset.valid === "true") return;
          const value = Number(sliderValue(spec, Number(slider.value)).toPrecision(9));
          commit(value);
        }
        function commit(value) {
          if (!Number.isFinite(value) || value < spec.minimum || value > spec.maximum) return;
          input.value = String(Number(displayValue(spec, value).toPrecision(8)));
          sizeValue(input);
          slider.value = String(sliderPosition(spec, value));
          slider.setAttribute("aria-valuetext", input.value + " " + displayUnit(spec));
          setDial(widget, slider, Number(slider.value));
          send("set", [spec.name, value]);
          updateGraphs();
        }
        slider.addEventListener("input", () => {
          const value = Number(sliderValue(spec, Number(slider.value)).toPrecision(9));
          commit(value);
        });
        if (!fader) dragging = wireKnob(slider, spec, point, () => {
          const value = defaults[spec.name];
          if (typeof value === "number") commit(value);
        });
        else {
          let held = false;
          slider.addEventListener("pointerdown", () => { held = true; slider.focus(); });
          for (const type of ["pointerup", "pointercancel", "lostpointercapture", "blur"])
            slider.addEventListener(type, () => { held = false; });
          dragging = () => held;
        }
        input.addEventListener("input", () => sizeValue(input));
        input.addEventListener("change", () => {
          const value = controllerValue(spec, input.valueAsNumber);
          if (input.value && input.checkValidity() && Number.isFinite(value)) commit(value);
          else { localNotice = "Value outside the musical control range"; render(); }
        });
        const value = element("div", undefined, "value");
        value.append(input, element("span", displayUnit(spec), "unit"));
        row.append(label, widget, value);
      }
      input.id = id;
      input.setAttribute("aria-describedby", observation.id);
      if (spec.choices.length) input.setAttribute("aria-label", placement.label + " (" + spec.name + ")");
      row.append(observation);
      target.append(row);
      elements.set(spec.name, {row, input, slider, widget, radios, toggle, glyph, observation, spec, dragging});
    }
    updateGraphs();
  }

  function sizeValue(input) {
    input.style.setProperty("--value-chars", Math.max(2, Math.min(9, input.value.length + 1)) + "ch");
  }

  function drawWave(canvas, choice) {
    if (canvas.dataset.wave === choice) return;
    canvas.dataset.wave = choice;
    const ctx = canvas.getContext("2d");
    ctx.clearRect(0,0,50,40);
    const pulse = duty => [[0,0],[0,1],[duty,1],[duty,0],[1,0]];
    const paths = {
      sine: Array.from({length:33}, (_,i) => [i/32, (1+Math.sin(2*Math.PI*i/32))/2]),
      triangle:[[0,1],[.5,0],[1,1]],
      saw:[[0,0],[1,1],[1,0]], reverse_saw:[[0,1],[1,0],[1,1]],
      square:pulse(.5), wide_pulse:pulse(.25), narrow_pulse:pulse(.125),
      triangle_saw:[[0,.5],[.5,.25],[1,1],[1,.5]],
    };
    if (!paths[choice]) return;
    ctx.beginPath();
    paths[choice].forEach(([x,y],i) => {
      const px=3+x*44, py=32-y*24;
      if (i) ctx.lineTo(px,py); else ctx.moveTo(px,py);
    });
    ctx.strokeStyle="#e9b361"; ctx.lineWidth=2.6; ctx.lineJoin="round"; ctx.stroke();
  }

  const graphCache = new Map();
  function graphValue(name) {
    const entry = elements.get(name);
    if (!connected() || !entry || entry.input.disabled || !entry.input.value) return null;
    if (entry.spec.choices.length) return entry.spec.choices.includes(entry.input.value) ? entry.input.value : null;
    return entry.input.checkValidity() ? controllerValue(entry.spec, entry.input.valueAsNumber) : null;
  }

  function drawGraph(id, points, color, message, filter = false) {
    const canvas = $(id), w = canvas.clientWidth, h = canvas.clientHeight;
    if (!w || !h) return;
    const dpr = Math.min(3, window.devicePixelRatio || 1);
    const signature = JSON.stringify([w,h,dpr,points,message]);
    if (graphCache.get(id) === signature) return;
    graphCache.set(id, signature);
    canvas.width = Math.round(w * dpr); canvas.height = Math.round(h * dpr);
    const ctx = canvas.getContext("2d");
    ctx.scale(dpr,dpr);
    const l = filter ? 30 : 8, r = w - 9, t = 20, b = h - (filter ? 18 : 8);
    if (r <= l || b <= t) return;
    ctx.strokeStyle = "#2b333a"; ctx.lineWidth = 1;
    ctx.font = "10px system-ui"; ctx.fillStyle = "#a6b0b8";
    const ticks = filter ? [0,-24,-48,-60] : [1,.75,.5,.25,0];
    for (const tick of ticks) {
      const y = filter ? b - (b-t)*(tick+60)/66 : b-(b-t)*tick;
      ctx.beginPath(); ctx.moveTo(l,y); ctx.lineTo(r,y); ctx.stroke();
      if (filter) ctx.fillText(String(tick), 3, y+3);
    }
    if (filter) for (const [frequency,label] of [[20,"20"],[100,"100"],[1000,"1k"],[10000,"10k"],[20000,"20k"]]) {
      const x = l+(r-l)*Math.log10(frequency/20)/3;
      ctx.beginPath(); ctx.moveTo(x,t); ctx.lineTo(x,b); ctx.stroke();
      ctx.textAlign = frequency === 20 ? "left" : frequency === 20000 ? "right" : "center";
      ctx.fillText(label,x,b+12);
    }
    if (!points) {
      ctx.textAlign = "center"; ctx.fillText(message, w/2, (t+b)/2+4);
      return;
    }
    const xy = pair => [l+(r-l)*pair[0], b-(b-t)*pair[1]];
    ctx.beginPath();
    points.forEach((pair,i) => { const [x,y] = xy(pair); if (i) ctx.lineTo(x,y); else ctx.moveTo(x,y); });
    ctx.strokeStyle = color; ctx.lineWidth = 1.8; ctx.stroke();
    ctx.lineTo(r,b); ctx.lineTo(l,b); ctx.closePath();
    ctx.fillStyle = color + "20"; ctx.fill();
  }

  function updateGraphs() {
    const cutoff = graphValue("filter.cutoff"), res = graphValue("filter.resonance"), drive = graphValue("filter.drive");
    const available = [cutoff,res,drive].every(Number.isFinite);
    const valid = available && ladderDb(600,cutoff,res,drive) !== null;
    const response = valid ? Array.from({length:161}, (_,i) => {
      const t = i/160, db = ladderDb(20*10**(3*t),cutoff,res,drive);
      return [t,Math.max(0,Math.min(1,(db+60)/66))];
    }) : null;
    drawGraph("filter-graph", response, "#e9b361",
      available ? "Self-oscillation region · no linear preview" : "No parameter observation", true);
    for (const [prefix,color] of [["filter_env","#82c4d6"],["amp_env","#e9b361"]]) {
      const stages = ["attack","decay","sustain","release"].map(key => graphValue(prefix+"."+key));
      drawGraph(prefix+"-graph", envelopeShape(...stages,graphValue("contour.release_mode")), color, "No parameter observation");
    }
  }

  function describe(value, raw) {
    if (value === null || value === undefined) return raw == null ? "—" : "raw " + raw;
    return typeof value === "number" ? Number(value.toPrecision(6)).toString() : value;
  }

  function render() {
    const mode = attached ? configuring() ? "switching" : state?.mode || "attaching" : "not attached";
    $("status").textContent = mode + (state?.playback && attached ? " · " + state.playback.status.backend : "");
    $("status").dataset.mode = mode;
    if (mode !== previousMode) {
      if (mode === "connected") $("connection-details").open = false;
      if (["not attached", "fault", "disconnected"].includes(mode))
        $("connection-details").open = true;
    }
    const modeChanged = mode !== previousMode;
    previousMode = mode;
    $("generation").textContent = attached && state?.generation ? "Generation " + state.generation : "";
    const mute = state?.playback?.status.host_mute;
    $("mute-indicator").textContent = attached && mute ?
      (mute.pending ? "· Mute transition" : mute.completed_muted ? "· Muted" : "") : "";
    const instrument = attached ? state?.playback?.instrument_mode : null;
    const managed = attached && state?.managed;
    const generation = attached && state?.generation || null;
    if (generation !== previousGeneration || (managed && modeChanged && ["disconnected","fault"].includes(mode))) {
      if (managed && state?.configured_voices) $("voice-count").value = String(state.configured_voices);
      if (generation !== previousGeneration) {
        keyboard.clear();
        bend.value = "8192"; mod.value = "0";
        wheelVisual(bend); wheelVisual(mod);
        $("sustain").checked = false;
      }
    }
    previousGeneration = generation;
    const voiceLabel = instrument === "mono" ? "Mono" : instrument === "poly" ?
      (managed ? "Poly · " + state.configured_voices + " voices" : "Poly") : "—";
    $("instrument-mode").textContent = voiceLabel;
    $("voice-mode").textContent = voiceLabel;
    $("feedback-description").textContent = instrument === "poly" ?
      "External input and feedback · Mono only" :
      "Feedback · post-VCA return · Fixed delay 512 samples";
    $("managed-controls").hidden = !managed;
    $("voice-count").disabled = !managed || configuring() || !["connected","disconnected","fault"].includes(mode);
    $("configure-voices").textContent = connected() ? "Apply" : "Start";
    $("configure-voices").disabled = $("voice-count").disabled ||
      (connected() && Number($("voice-count").value) === state.configured_voices) ||
      keyboard.sources.size > 0 || state?.pending > 0 ||
      queue.items.length > 0 || (inFlight && inFlight.action !== "snapshot");
    for (const id of ["discover","instances","connect"]) $(id).hidden = managed;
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
    for (const option of $("factory").options) {
      option.disabled = instrument === "poly" &&
        !!factoryCatalog.find(x => x.id === option.value)?.mono_only;
    }
    if ($("factory").selectedOptions[0]?.disabled) $("factory").value = "";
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
    for (const [name, {row, input, slider, widget, radios, toggle, glyph, observation, spec, dragging}] of elements) {
      const value = values.get(name);
      input.disabled = !value;
      if (slider) slider.disabled = !value;
      for (const radio of radios) radio.disabled = !value;
      const pending = inFlight?.action === "set" && inFlight.args[0] === name ||
        queue.items.some(cmd => cmd.action === "set" && cmd.args[0] === name);
      if (!pending && (!value || (document.activeElement !== input && !dragging()))) {
        if (spec.choices.length) input.value = value?.requested ?? "";
        else {
          const x = value?.requested;
          input.value = typeof x === "number" ? describe(displayValue(spec, x)) : "";
          sizeValue(input);
          if (typeof x === "number" && x >= spec.minimum && x <= spec.maximum) {
            slider.value = String(sliderPosition(spec, x));
            slider.setAttribute("aria-valuetext", input.value + " " + displayUnit(spec));
            setDial(widget, slider, Number(slider.value));
          } else {
            slider.value = "0";
            slider.setAttribute("aria-valuetext", "No observation");
            setDial(widget, slider, 0, false);
          }
        }
      }
      if (glyph) drawWave(glyph, input.value);
      for (const radio of radios) radio.checked = radio.value === input.value;
      if (toggle) {
        toggle.disabled = !value || !spec.choices.includes(input.value);
        toggle.textContent = input.value ? input.value.toUpperCase() : "—";
        toggle.setAttribute("aria-pressed", String(input.value === "on"));
      }
      const kind = observationKind(spec, value, pending, connected());
      const monoOnly = instrument === "poly" &&
        !state.playback.available_controls.includes(name);
      row.dataset.observation = monoOnly ? "mono-only" : kind;
      row.title = monoOnly ? "Available in mono mode only" : "";
      const prefix = {pending: "Pending · ", outside: "Outside musical range · ",
        different: "Requested/applied differ · ", unavailable: "Unavailable · "}[kind] || "";
      observation.textContent = monoOnly ? "Mono only" : prefix + (value ?
        "Requested " + describe(value.requested, value.requested_raw) +
        " · Applied " + describe(value.applied, value.applied_raw) +
        " · " + spec.unit + " · frame " + value.frame : "No observation");
    }
    $("midi-source").textContent = connected() ? state.playback.midi_source +
      (canPlay() ? " · shared MIDI" : " · virtual MIDI unavailable") : "Virtual MIDI unavailable";
    $("engine-summary").textContent = connected() ?
      state.playback.status.sample_rate + " Hz · Block " + state.playback.status.max_block : "";
    $("factory").title = $("factory-description").textContent;
    $("recall-factory").title = "Release keys and sustain; recall is sequential. " +
      $("factory-description").textContent;
    const gain = values.get("master.gain")?.requested;
    $("master-control").title = typeof gain === "number" && gain >= 0 ?
      "Requested gain: " + (gain === 0 ? "−∞" : (20 * Math.log10(gain)).toFixed(1)) + " dB (not dBFS)" : "";
    updateGraphs();
    for (const action of ["bend","center-bend","modulation_wheel","sustain","all_notes_off","kill"])
      $(action).disabled = !canPlay();
    $("mute").disabled = $("unmute").disabled = !connected() || !state.playback.mute_supported;
    if (!canPlay()) {
      keyboard.clear();
      bending = false;
      bend.value = "8192"; wheelVisual(bend);
    }
    for (const [note, key] of keys) {
      key.disabled = !canPlay() || !keyboardVisible;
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
          if (data.defaults) defaults = data.defaults;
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

  $("patch-toggle").onclick = () => {
    const open = $("view-patches").hidden;
    $("view-patches").hidden = !open;
    $("patch-toggle").setAttribute("aria-expanded", String(open));
    if (open) $("workspace").scrollTop = 0;
  };
  $("show-observations").onchange = () => {
    document.body.classList.toggle("show-observations", $("show-observations").checked);
  };

  $("voice-count").onchange = render;
  $("configure-voices").onclick = () => {
    if (keyboard.sources.size) return;
    if (connected() && !window.confirm("Release physical keys and sustain. Switch voices? The managed daemon will restart with output muted.")) return;
    localNotice = "";
    send("configure", [state.generation, Number($("voice-count").value)]);
    render();
  };
  $("attach").onclick = () => { localNotice = ""; send("attach"); };
  $("discover").onclick = () => { localNotice = ""; send("discover"); };
  $("instances").onchange = render;
  $("connect").onclick = () => { localNotice = ""; send("connect", [$("instances").value]); };
  $("disconnect").onclick = () => {
    queue.clear(); keyboard.clear(); send("disconnect"); render();
  };
  const bend = $("bend"), mod = $("modulation_wheel");
  let bending = false, lastBend = -Infinity;
  function wheelVisual(input) {
    input.style.setProperty("--level", Number(input.value) / Number(input.max) * 100 + "%");
  }
  function centerBend() {
    bend.value = "8192"; wheelVisual(bend);
    if (canPlay()) send("bend", [8192]);
  }
  bend.addEventListener("pointerdown", () => { bending = true; lastBend = -Infinity; });
  bend.addEventListener("input", () => {
    wheelVisual(bend);
    const now = performance.now();
    if (canPlay() && (!bending || now - lastBend >= 50)) {
      lastBend = now; send("bend", [Number(bend.value)]);
    }
  });
  const finishBend = () => {
    if (bending) { bending = false; centerBend(); }
  };
  window.addEventListener("pointerup", finishBend);
  window.addEventListener("pointercancel", finishBend);
  bend.addEventListener("keyup", event => {
    if (["ArrowUp","ArrowDown","ArrowLeft","ArrowRight","Home","End","PageUp","PageDown"].includes(event.key))
      centerBend();
  });
  $("center-bend").onclick = centerBend;
  mod.oninput = () => wheelVisual(mod);
  mod.onchange = () => { if (canPlay()) send("modulation_wheel", [Number(mod.value)]); };
  wheelVisual(bend); wheelVisual(mod);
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

  function buildKeyboard() {
    keys.clear();
    $("keyboard").replaceChildren();
    const layout = keyboardLayout(firstNote);
    const pitchName = note => noteNames[note % 12] + (Math.floor(note / 12) - 1);
    for (const {note, black, left} of layout) {
      const pitch = pitchName(note);
      const key = element("button", undefined, "key" + (black ? " black" : ""));
      key.type = "button";
      key.setAttribute("aria-label", pitch);
      key.title = pitch;
      if (black) key.style.setProperty("--left", left + "%");
      if (note % 12 === 0) key.append(element("span", pitch));
      key.disabled = true;
      key.addEventListener("pointerdown", event => {
        if (!canPlay() || !keyboardVisible || event.button !== 0) return;
        event.preventDefault();
        key.setPointerCapture(event.pointerId);
        keyboard.press("pointer:" + event.pointerId, note); render();
      });
      for (const event of ["pointerup","pointercancel","lostpointercapture"])
        key.addEventListener(event, e => { keyboard.release("pointer:" + e.pointerId); render(); });
      key.addEventListener("keydown", event => {
        if (!canPlay() || !keyboardVisible || ![" ", "Enter"].includes(event.key)) return;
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
    }
    $("keyboard-range").textContent = pitchName(firstNote) + "–" + pitchName(firstNote+48) + " · 49 keys";
    $("octave-down").disabled = firstNote === 0;
    $("octave-up").disabled = firstNote === 72;
  }
  function transpose(delta) {
    const next = Math.max(0,Math.min(72,firstNote+delta));
    if (next === firstNote) return;
    keyboard.releaseAll();
    firstNote = next; buildKeyboard(); render();
  }
  $("octave-down").onclick = () => transpose(-12);
  $("octave-up").onclick = () => transpose(12);
  $("keyboard-toggle").onclick = () => {
    keyboardVisible = !keyboardVisible;
    if (!keyboardVisible) { keyboard.releaseAll(); finishBend(); }
    $("keyboard-deck").hidden = !keyboardVisible;
    $("keyboard-toggle").textContent = keyboardVisible ? "Hide keyboard" : "Show keyboard";
    $("keyboard-toggle").setAttribute("aria-expanded", String(keyboardVisible));
    render();
  };
  buildKeyboard();
  const resizeObserver = new ResizeObserver(updateGraphs);
  for (const canvas of document.querySelectorAll(".graph canvas")) resizeObserver.observe(canvas);

  window.addEventListener("keydown", event => {
    const i = mapping.indexOf(event.key.toLowerCase());
    if (!canPlay() || !keyboardVisible || i < 0 || event.ctrlKey || event.metaKey || event.altKey ||
        (["SELECT","TEXTAREA"].includes(event.target.tagName) ||
         (event.target.tagName === "INPUT" && !["range","checkbox"].includes(event.target.type))) ||
        event.target.isContentEditable) return;
    event.preventDefault();
    if (!event.repeat) keyboard.press("key:" + event.code, firstNote + 24 + i);
    render();
  });
  window.addEventListener("keyup", event => { keyboard.release("key:" + event.code); render(); });
  const release = () => { keyboard.releaseAll(); finishBend(); render(); };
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
