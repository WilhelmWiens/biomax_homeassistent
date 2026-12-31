// Home Assistant dashboard card: draws the BioMax fan curve and lets you edit it by dragging.
// Changes stay in the card until Apply, because the controller does not check the values.
//
//   type: custom:biomax-fan-curve-card
//   title: Fan curve                 # optional
//   prefix: biomax_io_box            # optional, found automatically when there is one device
//   entities: [number.a, ...]        # optional, all 12 in curve order, if you renamed them
//   fan_output: sensor.my_fan        # optional, fan output in %, drawn as a dot and a dashed line
//   fan_speed: sensor.my_fan_rpm     # optional, shown next to the output

const KEYS = ["start", ...Array.from({ length: 11 }, (_, i) => `point_${i + 1}`)];
const LABELS = ["Start", ...Array.from({ length: 11 }, (_, i) => `${i + 1}`)];
const HEIGHT = 260;
const PAD = { left: 40, right: 16, top: 26, bottom: 40 };
const SVG = "http://www.w3.org/2000/svg";

const svg = (tag, attrs = {}, text) => {
  const node = document.createElementNS(SVG, tag);
  for (const [name, value] of Object.entries(attrs)) node.setAttribute(name, value);
  if (text !== undefined) node.textContent = text;
  return node;
};

const numeric = (state) => {
  const value = state ? parseFloat(state.state) : NaN;
  return Number.isFinite(value) ? value : null;
};

const STYLE = `
  .content { padding: 0 16px 16px; color: var(--primary-text-color, #222); }
  svg { display: block; width: 100%; height: ${HEIGHT}px; user-select: none; -webkit-user-select: none; }
  text { font-size: 12px; fill: var(--secondary-text-color, #666); }
  .grid { stroke: var(--divider-color, #ddd); stroke-width: 1; }
  .saved { fill: none; stroke: var(--secondary-text-color, #777); stroke-width: 1.5; opacity: .6; }
  .area { fill: var(--primary-color, #03a9f4); opacity: .12; }
  .line { fill: none; stroke: var(--primary-color, #03a9f4); stroke-width: 2; stroke-linejoin: round; }
  .now { stroke: var(--primary-text-color, #222); stroke-width: 1.5; stroke-dasharray: 5 4; }
  .live { pointer-events: none; }
  .live circle { fill: var(--warning-color, #ffa600); stroke: var(--ha-card-background, var(--card-background-color, #fff)); stroke-width: 2; }
  .live text { fill: var(--primary-text-color, #222); font-weight: 700; text-anchor: middle; }
  .handle { cursor: ns-resize; touch-action: none; outline: none; }
  .handle .hit { fill: transparent; }
  .handle .dot { fill: var(--primary-color, #03a9f4); stroke: var(--ha-card-background, var(--card-background-color, #fff)); stroke-width: 2; }
  .handle.selected .ring, .handle:focus-visible .ring { opacity: 1; }
  .ring { fill: none; stroke: var(--primary-color, #03a9f4); stroke-width: 2; opacity: 0; }
  .value { text-anchor: middle; fill: var(--primary-text-color, #222); pointer-events: none; }
  .selected .value { font-weight: 700; }
  .row { display: flex; align-items: center; gap: 8px; margin-top: 8px; }
  .name { flex: 1; min-width: 110px; }
  .amount { min-width: 48px; text-align: center; font-weight: 600; }
  button { font: inherit; min-height: 40px; min-width: 40px; padding: 0 14px; border-radius: 8px; cursor: pointer;
    border: 1px solid var(--divider-color, #ccc); background: transparent; color: var(--primary-text-color, #222); }
  button.apply { background: var(--primary-color, #03a9f4); color: var(--text-primary-color, #fff); border-color: transparent; }
  button:disabled { opacity: .4; cursor: default; }
  .status { flex: 1; min-width: 0; overflow-wrap: anywhere; color: var(--secondary-text-color, #666); }
  .status.error { color: var(--error-color, #b00020); }
  .legend { color: var(--secondary-text-color, #666); font-size: 12px; min-height: 18px; }
  [hidden] { display: none !important; }
`;

class BioMaxFanCurveCard extends HTMLElement {
  constructor() {
    super();
    this.attachShadow({ mode: "open" });
    this._draft = new Map(); // point index -> value not sent yet
    this._sent = new Map(); // point index -> value sent, until Home Assistant reports the entity again
    this._selected = 0;
    this._width = 400;
    this._busy = false;
    this._error = "";
  }

  static getStubConfig() {
    return {};
  }

  setConfig(config) {
    if (config.entities && (!Array.isArray(config.entities) || config.entities.length !== KEYS.length))
      throw new Error(`entities needs all ${KEYS.length} numbers: the curve start, then points 1 to 11`);
    this._config = config;
    this._draft.clear();
    this._sent.clear();
    this._error = "";
    this._build();
    this._update();
  }

  set hass(hass) {
    const before = this._hass;
    this._hass = hass;
    if (!this._config) return;
    const previous = this._ids;
    this._ids = this._findEntities();
    for (const index of [...this._sent.keys()]) {
      const id = this._ids[index];
      if (previous && before && before.states[id] !== hass.states[id]) this._sent.delete(index);
    }
    this._update();
  }

  getCardSize() {
    return 7;
  }

  getGridOptions() {
    return { columns: 12, min_columns: 6 };
  }

  connectedCallback() {
    this._observer = new ResizeObserver(([entry]) => {
      if (entry.contentRect.width > 0) {
        this._width = entry.contentRect.width;
        this._update();
      }
    });
    if (this._svg) this._observer.observe(this._svg);
  }

  disconnectedCallback() {
    this._observer?.disconnect();
    this._observer = undefined;
  }

  _findEntities() {
    if (this._config.entities) return this._config.entities;
    let prefix = this._config.prefix;
    if (!prefix) {
      const first = Object.keys(this._hass.states).find((id) => /^number\..*fan_curve_(start|point_\d+)$/.test(id));
      prefix = first ? first.replace(/^number\./, "").replace(/_?fan_curve_(start|point_\d+)$/, "") : "";
    }
    this._prefix = prefix;
    return KEYS.map((key) => `number.${prefix ? `${prefix}_` : ""}fan_curve_${key}`);
  }

  // The option from the card, else the usual name, else a sensor with that ending on the same device.
  _sensorId(key) {
    if (this._config[key]) return this._config[key];
    const usual = `sensor.${this._prefix ? `${this._prefix}_` : ""}${key}`;
    if (this._hass.states[usual]) return usual;
    const registry = this._hass.entities ?? {};
    const device = registry[this._ids[0]]?.device_id;
    const found = Object.keys(this._hass.states).find(
      (id) => device && registry[id]?.device_id === device && id.startsWith("sensor.") && id.endsWith(key),
    );
    return found ?? usual;
  }

  _state(index) {
    return this._hass?.states[this._ids?.[index]];
  }

  _saved(index) {
    return numeric(this._state(index));
  }

  _value(index) {
    return this._draft.get(index) ?? this._sent.get(index) ?? this._saved(index);
  }

  _limits(index) {
    const { min = 0, max = 100, step = 1 } = this._state(index)?.attributes ?? {};
    return { min: Number(min), max: Number(max), step: Number(step) || 1 };
  }

  _setValue(index, value) {
    if (this._busy || this._saved(index) === null) return;
    const { min, max, step } = this._limits(index);
    const snapped = Number((min + Math.round((value - min) / step) * step).toFixed(3));
    const next = Math.min(max, Math.max(min, snapped));
    if (next === (this._sent.get(index) ?? this._saved(index))) this._draft.delete(index);
    else this._draft.set(index, next);
    this._error = "";
    this._update();
  }

  _select(index) {
    this._selected = index;
    this._update();
  }

  _x(index) {
    return PAD.left + 10 + (index * (this._width - PAD.left - PAD.right - 20)) / (KEYS.length - 1);
  }

  _y(value) {
    return HEIGHT - PAD.bottom - (value / 100) * (HEIGHT - PAD.top - PAD.bottom);
  }

  _build() {
    const root = this.shadowRoot;
    root.innerHTML = `
      <style>${STYLE}</style>
      <ha-card>
        <div class="content">
          <div class="problem" hidden></div>
          <div class="editor">
            <svg role="group" aria-label="Fan curve"></svg>
            <div class="legend"></div>
            <div class="row">
              <span class="name"></span>
              <button class="less" aria-label="Lower">&minus;</button>
              <span class="amount"></span>
              <button class="more" aria-label="Higher">+</button>
            </div>
            <div class="row">
              <span class="status" role="status"></span>
              <button class="discard">Discard</button>
              <button class="apply">Apply</button>
            </div>
          </div>
        </div>
      </ha-card>`;
    const find = (selector) => root.querySelector(selector);
    find("ha-card").header = this._config.title ?? "Fan curve";
    this._svg = find("svg");
    this._dom = {};
    for (const name of ["problem", "editor", "legend", "name", "amount", "less", "more", "status", "discard", "apply"])
      this._dom[name] = find(`.${name}`);

    this._grid = [0, 25, 50, 75, 100].map((value) => {
      const line = svg("line", { class: "grid", x1: PAD.left, y1: this._y(value), y2: this._y(value) });
      this._svg.append(
        line,
        svg("text", { x: PAD.left - 6, y: this._y(value) + 4, "text-anchor": "end" }, `${value}%`),
      );
      return line;
    });
    this._area = svg("path", { class: "area" });
    this._savedLine = svg("path", { class: "saved" });
    this._now = svg("line", { class: "now", x1: PAD.left });
    this._line = svg("path", { class: "line" });
    this._axis = svg("text", { y: HEIGHT - 4, "text-anchor": "middle" }, "Curve point");
    this._svg.append(this._area, this._savedLine, this._now, this._line, this._axis);
    this._ticks = LABELS.map((label) => svg("text", { y: HEIGHT - 22, "text-anchor": "middle" }, label));
    this._svg.append(...this._ticks);
    this._handles = LABELS.map((_, index) => this._buildHandle(index));
    this._svg.append(...this._handles);
    this._live = svg("g", { class: "live" });
    this._live.append(svg("circle", { r: 8 }), svg("text", { y: 23 }));
    this._svg.append(this._live);

    this._dom.less.addEventListener("click", () => this._nudge(this._selected, -1));
    this._dom.more.addEventListener("click", () => this._nudge(this._selected, 1));
    this._dom.discard.addEventListener("click", () => {
      this._draft.clear();
      this._error = "";
      this._update();
    });
    this._dom.apply.addEventListener("click", () => this._apply());
    this._observer?.disconnect();
    this._observer?.observe(this._svg);
  }

  _buildHandle(index) {
    const handle = svg("g", { class: "handle", tabindex: 0, role: "slider", "aria-orientation": "vertical" });
    handle.append(
      svg("ellipse", { class: "hit", ry: 22 }),
      svg("circle", { class: "ring", r: 9 }),
      svg("circle", { class: "dot", r: 6 }),
      svg("text", { class: "value", y: -13 }),
    );
    let drag = null;
    handle.addEventListener("pointerdown", (event) => {
      if (event.button !== 0 || this._busy) return;
      this._select(index);
      const value = this._value(index);
      if (value === null) return;
      drag = { y: event.clientY, value };
      handle.setPointerCapture(event.pointerId);
    });
    handle.addEventListener("pointermove", (event) => {
      if (!drag) return;
      const percent = ((drag.y - event.clientY) / (HEIGHT - PAD.top - PAD.bottom)) * 100;
      this._setValue(index, drag.value + percent);
    });
    for (const type of ["pointerup", "pointercancel", "lostpointercapture"])
      handle.addEventListener(type, () => (drag = null));
    handle.addEventListener("focus", () => this._select(index));
    handle.addEventListener("keydown", (event) => {
      const steps = { ArrowUp: 1, ArrowRight: 1, ArrowDown: -1, ArrowLeft: -1, PageUp: 10, PageDown: -10 }[event.key];
      if (!steps) return;
      event.preventDefault();
      this._nudge(index, steps);
    });
    return handle;
  }

  _nudge(index, steps) {
    const value = this._value(index);
    if (value !== null) this._setValue(index, value + steps * this._limits(index).step);
  }

  async _apply() {
    if (this._busy) return;
    this._busy = true;
    this._error = "";
    this._update();
    try {
      for (const [index, value] of [...this._draft]) {
        this._sent.set(index, value);
        try {
          await this._hass.callService("number", "set_value", { entity_id: this._ids[index], value });
        } catch (error) {
          this._sent.delete(index);
          throw error;
        }
        this._draft.delete(index);
      }
    } catch (error) {
      this._error = `Not everything was sent: ${error?.message ?? error}`;
    } finally {
      this._busy = false;
      this._update();
      // If Home Assistant never reports the entity again, fall back to what it has.
      setTimeout(() => {
        this._sent.clear();
        this._update();
      }, 5000);
    }
  }

  // Where on the curve the fan is now, as a point index with a fraction. The controller does not
  // report this, so it is the first place where the curve has the current output. An output outside
  // the curve (fan off, air cleaning) goes to the nearest end.
  _position(curve, output) {
    for (let i = 0; i < curve.length - 1; ++i) {
      const [a, b] = [curve[i], curve[i + 1]];
      if (output < Math.min(a, b) || output > Math.max(a, b)) continue;
      return a === b ? i : i + (output - a) / (b - a);
    }
    const nearLow = output < Math.min(...curve);
    return nearLow === curve[0] <= curve[curve.length - 1] ? 0 : curve.length - 1;
  }

  _path(values) {
    let path = "";
    let pen = "M";
    values.forEach((value, index) => {
      if (value === null) {
        pen = "M";
        return;
      }
      path += `${pen}${this._x(index).toFixed(1)},${this._y(value).toFixed(1)}`;
      pen = "L";
    });
    return path;
  }

  _update() {
    if (!this._hass || !this._svg) return;
    this._ids ??= this._findEntities();
    const missing = this._ids.filter((id) => !this._hass.states[id]);
    this._dom.problem.hidden = missing.length === 0;
    this._dom.editor.hidden = missing.length > 0;
    if (missing.length) {
      this._dom.problem.textContent =
        `Enable these entities on the BioMax device page (they are disabled by default), ` +
        `then wait about 30 seconds: ` +
        (missing.length === KEYS.length ? `"Fan curve start" and "Fan curve point 1" to "11"` : missing.join(", "));
      return;
    }

    const values = KEYS.map((_, index) => this._value(index));
    const saved = KEYS.map((_, index) => this._sent.get(index) ?? this._saved(index));
    const right = this._width - PAD.right;
    this._svg.setAttribute("viewBox", `0 0 ${this._width} ${HEIGHT}`);
    this._grid.forEach((line) => line.setAttribute("x2", right));
    this._axis.setAttribute("x", (PAD.left + right) / 2);
    this._line.setAttribute("d", this._path(values));
    this._savedLine.setAttribute("d", this._draft.size ? this._path(saved) : "");
    this._area.setAttribute(
      "d",
      values.includes(null)
        ? ""
        : `${this._path(values)}L${this._x(KEYS.length - 1)},${this._y(0)}L${this._x(0)},${this._y(0)}Z`,
    );

    const outputId = this._sensorId("fan_output");
    const output = numeric(this._hass.states[outputId]);
    const speed = numeric(this._hass.states[this._sensorId("fan_speed")]);
    const live = output !== null && !saved.includes(null);
    this._live.style.display = live ? "" : "none";
    if (live) {
      const shown = Math.min(100, Math.max(0, output));
      this._live.setAttribute("transform", `translate(${this._x(this._position(saved, shown))},${this._y(shown)})`);
      const label = this._live.querySelector("text");
      label.textContent = `${Math.round(output)}%`;
      label.setAttribute("y", shown < 12 ? -14 : 23); // keep clear of the axis
    }
    this._now.style.display = output === null ? "none" : "";
    if (output !== null) {
      const y = this._y(Math.min(100, Math.max(0, output)));
      this._now.setAttribute("x2", right);
      this._now.setAttribute("y1", y);
      this._now.setAttribute("y2", y);
    }
    this._dom.legend.textContent = [
      output === null
        ? `No fan dot: ${outputId} ${this._hass.states[outputId] ? "has no value yet" : "not found"}`
        : `Orange dot: fan now, ${Math.round(output)}%${speed === null ? "" : ` (${Math.round(speed)} rpm)`}`,
      this._draft.size ? "Grey line: current curve" : "",
    ].filter(Boolean).join(" · ");

    this._handles.forEach((handle, index) => {
      const value = values[index];
      const { min, max } = this._limits(index);
      this._ticks[index].setAttribute("x", this._x(index));
      handle.style.display = value === null ? "none" : "";
      handle.classList.toggle("selected", index === this._selected);
      if (value === null) return;
      handle.setAttribute("transform", `translate(${this._x(index)},${this._y(value)})`);
      // Neighbouring points must not cover each other's touch area on a narrow card.
      handle.querySelector(".hit").setAttribute("rx", Math.min(22, (this._x(1) - this._x(0)) / 2));
      handle.setAttribute("aria-label", this._name(index));
      handle.setAttribute("aria-valuemin", min);
      handle.setAttribute("aria-valuemax", max);
      handle.setAttribute("aria-valuenow", value);
      handle.setAttribute("aria-valuetext", `${value}%`);
      handle.querySelector(".value").textContent = value;
    });

    const value = values[this._selected];
    this._dom.name.textContent = this._name(this._selected);
    this._dom.amount.textContent = value === null ? "–" : `${value}%`;
    this._dom.less.disabled = this._dom.more.disabled = this._busy || value === null;
    this._dom.discard.disabled = this._busy || !this._draft.size;
    this._dom.apply.disabled = this._busy || !this._draft.size || values.includes(null);
    const count = this._draft.size;
    this._dom.status.classList.toggle("error", Boolean(this._error));
    this._dom.status.textContent =
      this._error ||
      (this._busy
        ? "Sending…"
        : values.includes(null)
          ? "Waiting for the controller's values"
          : count
            ? `${count} change${count > 1 ? "s" : ""} not sent`
            : "Drag a point to change it");
  }

  _name(index) {
    return index === 0 ? "Curve start" : `Curve point ${index}`;
  }
}

if (!customElements.get("biomax-fan-curve-card")) {
  customElements.define("biomax-fan-curve-card", BioMaxFanCurveCard);
  window.customCards = window.customCards || [];
  window.customCards.push({
    type: "biomax-fan-curve-card",
    name: "BioMax fan curve",
    description: "Shows the BioMax fan curve and lets you change it by dragging its points",
  });
}
