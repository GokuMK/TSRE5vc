// ---------------------------------------------------------------------
//  rmlshim.js - emulates the small slice of the RmlUi Lua API (and the
//  Lua 5.4 stdlib) that linux.lua uses, so the transpiled script runs
//  unchanged in a browser.  Pointer events stand in for RmlUi mouse/touch.
// ---------------------------------------------------------------------
(function () {
  var EP = Element.prototype;
  function def(name, get, set) {
    Object.defineProperty(EP, name, { get: get, set: set, configurable: true });
  }
  def('inner_rml', function () { return this.innerHTML; }, function (v) { this.innerHTML = String(v); });
  def('class_name', function () { return this.className; }, function (v) { this.className = v; });
  def('offset_left', function () { return this.offsetLeft; });
  def('offset_top', function () { return this.offsetTop; });
  def('offset_width', function () { return this.offsetWidth; });
  def('offset_height', function () { return this.offsetHeight; });
  def('absolute_left', function () { return this.getBoundingClientRect().left; });
  def('absolute_top', function () { return this.getBoundingClientRect().top; });
  def('scroll_top', function () { return this.scrollTop; }, function (v) { this.scrollTop = v; });
  def('scroll_height', function () { return this.scrollHeight; });
  def('parent_node', function () { return this.parentElement; });
  EP.SetClass = function (c, on) { this.classList.toggle(c, !!on); };
  EP.IsClassSet = function (c) { return this.classList.contains(c); };
  EP.SetAttribute = function (a, v) { this.setAttribute(a, v); };
  EP.GetAttribute = function (a) { return this.getAttribute(a); };
  EP.Focus = function () { this.focus({ preventScroll: true }); };
  Document.prototype.GetElementById = function (id) { return this.getElementById(id); };

  Object.defineProperty(Event.prototype, 'parameters', {
    configurable: true,
    get: function () {
      var k = this.key;
      if (k && k.length === 1) k = k.toLowerCase();
      return { mouse_x: this.clientX, mouse_y: this.clientY, button: this.button, key_identifier: k };
    }
  });
  Object.defineProperty(Event.prototype, 'current_element', { configurable: true, get: function () { return this.currentTarget; } });
  Object.defineProperty(Event.prototype, 'target_element', { configurable: true, get: function () { return this.target; } });
  Event.prototype.StopPropagation = function () { this.stopPropagation(); };
})();

var rmlui = { key_identifier: {
  UP: 'ArrowUp', DOWN: 'ArrowDown', LEFT: 'ArrowLeft', RIGHT: 'ArrowRight',
  RETURN: 'Enter', NUMPADENTER: 'Enter', ESCAPE: 'Escape', SPACE: ' ', BACK: 'Backspace', TAB: 'Tab',
  W: 'w', A: 'a', S: 's', D: 'd'
} };

// platform layer (Lua version lives in nebula.lua between --@lua-only markers)
function InputGet(el) { return el.value; }
function InputSet(el, v) { el.value = v; }
// The clock text: TSRE's is the run's (display), the browser's the computer's.
function NowText(kind) {
  if (kind === 'bar') return os.date('%a %d %b   %H:%M');
  if (kind === 'date') return os.date('%a %b %d %H:%M:%S %Y');
  return os.date('%H:%M:%S');
}

// ---- Lua stdlib subset ----
var math = {
  floor: Math.floor, ceil: Math.ceil, abs: Math.abs, sqrt: Math.sqrt, sin: Math.sin, cos: Math.cos,
  min: Math.min, max: Math.max, pi: Math.PI, huge: Infinity,
  random: function (a, b) {
    if (a === undefined) return Math.random();
    if (b === undefined) { b = a; a = 1; }
    return a + Math.floor(Math.random() * (b - a + 1));
  }
};
var string = {
  len: function (s) { return s.length; },
  upper: function (s) { return s.toUpperCase(); },
  lower: function (s) { return s.toLowerCase(); },
  rep: function (s, n) { return n > 0 ? s.repeat(n) : ''; },
  byte: function (s, i) { return s.charCodeAt((i || 1) - 1); },
  sub: function (s, i, j) {
    var L = s.length;
    if (j === undefined) j = -1;
    if (i < 0) i = Math.max(L + i + 1, 1); else if (i === 0) i = 1;
    if (j < 0) j = L + j + 1; else if (j > L) j = L;
    if (i > j) return '';
    return s.substring(i - 1, j);
  },
  find: function (s, p, init) {          // plain find only
    init = init || 1;
    if (init < 0) init = Math.max(s.length + init + 1, 1);
    var r = s.indexOf(p, init - 1);
    return r < 0 ? null : r + 1;
  },
  gsub: function (s, p, r) { return s.split(p).join(r); },   // plain patterns only
  format: function (fmt) {
    var args = Array.prototype.slice.call(arguments, 1), ai = 0;
    return fmt.replace(/%([-0]?)(\d*)(?:\.(\d+))?([dsf%])/g, function (m, flag, w, prec, t) {
      if (t === '%') return '%';
      var v = args[ai++], s;
      if (t === 'd') s = String(Math.trunc(v));
      else if (t === 'f') s = Number(v).toFixed(prec === undefined ? 6 : +prec);
      else s = String(v);
      w = +w || 0;
      while (s.length < w) s = flag === '-' ? s + ' ' : (flag === '0' ? '0' + s : ' ' + s);
      return s;
    });
  }
};
var os = {
  clock: function () { return performance.now() / 1000; },
  time: function () { return Math.floor(Date.now() / 1000); },
  date: function (f) {
    var d = new Date();
    var DN = ['Sun', 'Mon', 'Tue', 'Wed', 'Thu', 'Fri', 'Sat'];
    var MN = ['Jan', 'Feb', 'Mar', 'Apr', 'May', 'Jun', 'Jul', 'Aug', 'Sep', 'Oct', 'Nov', 'Dec'];
    function p(n) { return String(n).padStart(2, '0'); }
    return f.replace(/%([abdHMSYm])/g, function (m, c) {
      return ({ a: DN[d.getDay()], b: MN[d.getMonth()], d: p(d.getDate()), H: p(d.getHours()),
                M: p(d.getMinutes()), S: p(d.getSeconds()), Y: d.getFullYear(), m: p(d.getMonth() + 1) })[c];
    });
  }
};
function tostring(v) { return (v === null || v === undefined) ? 'nil' : String(v); }
function tonumber(v) { var n = Number(v); return isNaN(n) ? null : n; }

// ---- host loop: the browser plays the role of the C++ host ----
(function () {
  var last = performance.now();
  function frame(t) {
    var dt = Math.max(0, (t - last) / 1000);
    last = t;
    if (typeof OS_Tick === 'function') OS_Tick(dt);
    requestAnimationFrame(frame);
  }
  requestAnimationFrame(frame);
})();
