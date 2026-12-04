#include "CaptureScript.h"

juce::String getCaptureScript()
{
    return juce::String (R"JS(
(function () {
  if (window.__bugCapture) return;
  window.__bugCapture = true;
  if (typeof window.__bugPageGain !== "number") window.__bugPageGain = 1;

  var lastClickLabel = "";
  var lastClickAt = 0;
  // What was last pressed, so a sound's own card can be found from it.
  var lastClickTarget = null;
  var seen = {};
  var rec = null;

  function bugSend(payload) {
    try {
      if (!window.__JUCE__ || !window.__JUCE__.backend) return;
      window.__bugResult = (window.__bugResult || 0) + 1;
      window.__JUCE__.backend.emitEvent("__juce__invoke", {
        name: "bugPush",
        params: [payload],
        resultId: window.__bugResult
      });
    } catch (err) {}
  }

  function pageUrl() {
    var href = String(location.href || "");
    if (href.indexOf("data:") === 0) return "demo://bug";
    return href;
  }

  function pageTitle() {
    return document.title || "";
  }

  // The sound's description, capped so a long page stays short:
  // 1. the description box in the sound's own card, found from what was just
  //    pressed, then from the player that played last;
  // 2. on a page about one sound (og:audio:title), the page's description box,
  //    such as Freesound's #soundDescriptionSection;
  // 3. og:description, then twitter:description. The plain description tag is
  //    read only on a page about one sound; elsewhere it is the site's blurb.
  var descriptionBoxes = '[itemprop="description"], [id*="description" i], [class*="description" i]';

  // A box cut short on screen often keeps its whole text in its title.
  function boxText(box) {
    if (!box) return "";
    var shown = clean(box.innerText || box.textContent);
    var full = clean(box.getAttribute ? box.getAttribute("title") : "");
    // The title is the whole text when the screen shows the same words cut short or repeated.
    if (full.length >= 3 && (full.length > shown.length || shown.indexOf(full.slice(0, 20)) === 0)) return full;
    return shown;
  }

  // Climbs from a node until one level holds a description. Boxes with no text,
  // such as parts of a player, do not count, and a box inside another with the
  // same text counts once. Two different texts there means the climb left the
  // sound's card, so nothing is taken.
  function cardDescription(node) {
    for (var depth = 0; node && node.querySelectorAll && depth < 10; depth++) {
      var boxes = node.querySelectorAll(descriptionBoxes);
      var found = "";
      var several = false;
      for (var i = 0; i < boxes.length && !several; i++) {
        var text = boxText(boxes[i]);
        if (text.length < 3) continue;
        if (!found || text.indexOf(found) >= 0) found = text;
        else if (found.indexOf(text) < 0) several = true;
      }
      if (several) return "";
      if (found) return found;
      node = node.parentElement;
    }
    return "";
  }

  function pageDescription() {
    var text = "";
    try {
      var onePage = !!document.querySelector('meta[property="og:audio:title"]');
      if (lastClickTarget && (Date.now() - lastClickAt) < 8000) text = cardDescription(lastClickTarget);
      if (!text && lastMedia) text = cardDescription(lastMedia.parentElement);
      if (!text && onePage) {
        var boxes = document.querySelectorAll(descriptionBoxes);
        for (var b = 0; b < boxes.length && !text; b++) {
          var found = boxText(boxes[b]);
          if (found.length >= 3) text = found;
        }
      }
      if (!text) {
        var metas = ['meta[property="og:description"]', 'meta[name="twitter:description"]'];
        if (onePage) metas.push('meta[name="description"]');
        for (var i = 0; i < metas.length && !text; i++) {
          var tag = document.querySelector(metas[i]);
          if (tag) text = clean(tag.getAttribute("content"));
        }
      }
    } catch (err) {}
    return text.length > 1000 ? text.slice(0, 1000) : text;
  }

  function clean(text) {
    return String(text || "").replace(/\s+/g, " ").trim();
  }

  function usable(name) {
    var n = clean(name).toLowerCase();
    if (n.length < 2 || n.length > 120) return false;
    var blocked = { play: 1, pause: 1, stop: 1, button: 1, audio: 1, preview: 1, download: 1 };
    return !blocked[n];
  }

  function isBoilerplate(name) {
    var n = clean(name).toLowerCase();
    if (!usable(n)) return true;
    if (/^\d{1,2}:\d{2}(:\d{2})?$/.test(n)) return true;
    if (/^[\d\s:./-]+$/.test(n)) return true;
    // A level, rate, size, or time read-out such as "-12.45 dB" or "48 kHz".
    if (/^[-+]?\d+([.,]\d+)?\s*(db|dbfs|lufs|khz|hz|kbps|kb\/s|mb|kb|bit|bits|ms|sec|s|%)$/.test(n)) return true;
    var phrases = [
      "we use cookies", "accept all cookies", "accept cookies", "cookie settings",
      "cookie policy", "privacy policy", "manage cookies", "allow all", "reject all",
      "sign in", "log in", "subscribe", "close"
    ];
    for (var i = 0; i < phrases.length; i++) {
      if (n === phrases[i]) return true;
    }
    return false;
  }

  // A title shown twice in one element ("NameName" or "Name Name") reads once.
  function undouble(n) {
    var half = n.length / 2;
    if (n.length >= 4 && n.length % 2 === 0 && n.slice(0, half) === n.slice(half)) return n.slice(0, half);
    var spaced = n.match(/^(.{2,}?)\s+\1$/);
    return spaced ? spaced[1] : n;
  }

  function clipName(name) {
    var n = undouble(clean(name));
    var next = clean(n.replace(/^(play|pause|preview|stop)\b[\s:·•\-|/]+/i, ""));
    if (next.length >= 2 && next.length < n.length) return undouble(next);
    return n;
  }

  function titleFrom(node) {
    if (!node || node.innerText == null) return "";
    var lines = String(node.innerText).split(/\n+/);
    for (var i = 0; i < lines.length && i < 8; i++) {
      var line = clipName(lines[i]);
      if (!isBoilerplate(line)) return line;
    }
    return "";
  }

  function rowTitle(el) {
    var node = el;
    for (var i = 0; i < 8 && node && node !== document.body && node !== document.documentElement; i++) {
      var text = clean(node.innerText || "");
      if (text.length >= 2 && text.length <= 400) {
        var title = titleFrom(node);
        if (title) return title;
      }
      node = node.parentElement;
    }
    return "";
  }

  function recentClickName() {
    if (lastClickLabel && (Date.now() - lastClickAt) < 8000 && !isBoilerplate(lastClickLabel))
      return lastClickLabel;
    return "";
  }

  function textOf(el) {
    if (!el || !el.getAttribute) return "";
    var attr = el.getAttribute("aria-label") || el.getAttribute("title") || el.getAttribute("data-name") || el.getAttribute("data-title") || el.getAttribute("alt") || "";
    attr = clipName(attr);
    if (usable(attr)) return attr;
    var t = clipName(el.innerText || el.textContent || "");
    if (usable(t)) return t;
    return "";
  }

  function nameFromUrl(url) {
    try {
      var u = new URL(url, location.href);
      var parts = u.pathname.split("/").filter(Boolean);
      var last = decodeURIComponent(parts.length ? parts[parts.length - 1] : "");
      last = last.replace(/\.[a-z0-9]{1,5}$/i, "");
      return usable(last) ? clipName(last) : "";
    } catch (err) {
      return "";
    }
  }

  // A page about one sound names it in og:audio:title (Freesound does).
  function soundPageTitle() {
    var tag = document.querySelector('meta[property="og:audio:title"]');
    var title = tag ? clipName(tag.getAttribute("content")) : "";
    return title && !isBoilerplate(title) ? title : "";
  }

  // The page's heading, then its og:title without " by <artist>", for when nothing nearer names the sound.
  function pageMainTitle() {
    var heads = document.querySelectorAll("h1");
    var tries = [];
    if (heads.length === 1) tries.push(heads[0].innerText || heads[0].textContent);
    var og = document.querySelector('meta[property="og:title"]');
    if (og) tries.push(String(og.getAttribute("content") || "").replace(/\s+by\s+[^\s].*$/i, ""));
    for (var i = 0; i < tries.length; i++) {
      var t = clipName(tries[i]);
      if (t && !isBoilerplate(t)) return t;
    }
    return "";
  }

  function labelFor(el) {
    var page = soundPageTitle();
    if (page) return page;
    if (el) {
      var row = rowTitle(el);
      if (row) return row;
      var own = textOf(el);
      if (own && !isBoilerplate(own)) return own;
    }
    return recentClickName() || pageMainTitle();
  }

  function looksAudio(url, mime) {
    mime = String(mime || "").toLowerCase();
    if (mime.indexOf("audio/") === 0) return true;
    var path = String(url || "").split("?")[0].toLowerCase();
    return /\.(wav|aif|aiff|flac|mp3|ogg|opus|m4a|aac|caf)$/.test(path);
  }

  function b64FromBytes(bytes) {
    var out = "";
    var step = 0x6000;
    for (var i = 0; i < bytes.length; i += step) {
      var slice = bytes.subarray(i, Math.min(bytes.length, i + step));
      out += String.fromCharCode.apply(null, Array.prototype.slice.call(slice));
    }
    return btoa(out);
  }

  function fingerprint(rate, frames, bytes) {
    var h = 2166136261;
    // Small files are hashed in full, so two short one-shots never share a print.
    var step = bytes.length <= 2 * 1024 * 1024 ? 1 : Math.max(1, Math.floor(bytes.length / 4096));
    h ^= bytes.length;
    h = Math.imul(h, 16777619);
    h ^= (rate | 0);
    h = Math.imul(h, 16777619);
    h ^= (frames | 0);
    h = Math.imul(h, 16777619);
    for (var i = 0; i < bytes.length; i += step) {
      h ^= bytes[i];
      h = Math.imul(h, 16777619);
    }
    return (h >>> 0).toString(16) + ":" + frames + ":" + rate;
  }

  function sendBytes(meta, bytes, format) {
    if (!bytes || bytes.length < 64) return false;
    var fp = fingerprint(meta.sampleRate || 0, meta.frames || bytes.length, bytes);
    // One click can deliver the same bytes twice (play hook, play event, load).
    // A repeat after that is a fresh request; the app decides if it is a duplicate,
    // so a sound removed from the list can be grabbed again.
    var now = Date.now();
    if (seen[fp] && now - seen[fp] < 4000) return false;
    seen[fp] = now;
    var id = "c" + Math.random().toString(36).slice(2) + Date.now().toString(36);
    bugSend({
      op: "begin",
      id: id,
      format: format,
      name: meta.name || "clip",
      pageUrl: pageUrl(),
      pageTitle: pageTitle(), description: meta.description != null ? meta.description : pageDescription(),
      sourceUrl: meta.sourceUrl || "",
      sampleRate: meta.sampleRate || 0,
      channels: meta.channels || 0,
      frames: meta.frames || 0,
      loop: !!meta.loop,
      mime: meta.mime || ""
    });
    var chunkSize = 24 * 1024;
    var seq = 0;
    for (var offset = 0; offset < bytes.length; offset += chunkSize) {
      var slice = bytes.subarray(offset, Math.min(bytes.length, offset + chunkSize));
      bugSend({ op: "chunk", id: id, seq: seq, b64: b64FromBytes(slice) });
      seq += 1;
    }
    bugSend({ op: "end", id: id, count: seq });
    return true;
  }

  function sendFloats(meta, floats) {
    var bytes = new Uint8Array(floats.buffer, floats.byteOffset, floats.byteLength);
    return sendBytes(meta, bytes, "f32");
  }

  function captureBufferNode(node) {
    if (window.__bugTakeMode === "direct") {
      requestDirect("");
      return false;
    }
    var buffer = node && node.buffer;
    if (!buffer || !buffer.length || buffer.length > 48000 * 60 * 30) return false;
    var channels = buffer.numberOfChannels;
    var frames = buffer.length;
    var interleaved = new Float32Array(frames * channels);
    for (var c = 0; c < channels; c++) {
      var data = buffer.getChannelData(c);
      for (var i = 0; i < frames; i++) interleaved[i * channels + c] = data[i];
    }
    var name = labelFor(null) || nameFromUrl(pageUrl()) || "one shot";
    return sendFloats({
      name: name,
      sampleRate: buffer.sampleRate,
      channels: channels,
      frames: frames,
      loop: !!node.loop,
      sourceUrl: ""
    }, interleaved);
  }

)JS") + juce::String (R"JS(
  function needsStream(src) {
    var path = String(src || "").split("?")[0].toLowerCase();
    return path.indexOf(".m3u8") >= 0 || path.indexOf(".mpd") >= 0;
  }

  var armed = false;
  var maxSeconds = 0;
  var lastMedia = null;
  var lastBufferNode = null;
  var clickGen = 0;

  function limitLabel() {
    if (maxSeconds === 60) return "1 minute";
    if (maxSeconds > 0) return maxSeconds + " seconds";
    return "";
  }

  function userPlayed() {
    return lastClickAt > 0 && (Date.now() - lastClickAt) < 5000;
  }

  function mediaSrc(el) {
    if (!el) return "";
    var page = "";
    try { page = String(location.href || ""); } catch (err) {}
    var raw = null;
    try { raw = el.getAttribute("src"); } catch (err2) {}
    // A blank src attribute reads back as the page address. Capturing that
    // stores a file that cannot be read, and later sounds are then ignored.
    if (raw !== null && String(raw).length === 0) return "";
    var assigned = "";
    if (raw) {
      try { assigned = String(el.src || ""); } catch (err3) {}
    }
    var current = "";
    try { current = String(el.currentSrc || ""); } catch (err4) {}
    function usable(url) { return !!url && url !== page; }
    // The assigned file updates before currentSrc leaves the previous sound.
    if (usable(assigned) && assigned !== current) return assigned;
    if (usable(current)) return current;
    if (usable(assigned)) return assigned;
    return "";
  }

  function requestDirect(sourceUrl) {
    if (window.__bugTakeMode !== "direct") return false;
    var page = pageUrl();
    var src = sourceUrl || "";
    if (page.indexOf("http://") !== 0 && page.indexOf("https://") !== 0
        && src.indexOf("http://") !== 0 && src.indexOf("https://") !== 0)
      return false;
    var key = page + "\n" + src;
    if (key === window.__bugDirectKey) return true;
    window.__bugDirectKey = key;
    bugSend({ op: "direct", pageUrl: page, sourceUrl: src, pageTitle: pageTitle(), description: pageDescription() });
    return true;
  }

  function captureMedia(el, force) {
    if (window.__bugTakeMode === "direct") {
      requestDirect(el ? mediaSrc(el) : "");
      return false;
    }
    if (!el) return false;
    lastMedia = el;
    if (!force && !userPlayed()) return false;
    var src = mediaSrc(el);
    if (!src) return false;
    // Play, the play hook, and loadstart all fire for one click. A later click
    // is a new sound, even when the page reuses the player and its address.
    // A page that calls play() before it sets the new file gets a second look once the file changes.
    if (!force && el.__bugClick === clickGen && el.__bugClickSrc === src) return false;
    el.__bugClick = clickGen;
    el.__bugClickSrc = src;
    if (src.indexOf("mediasource:") === 0 || needsStream(src)) {
      if (force && (el.paused || el.ended)) return false;
      if (el.__bugStream) finishStream(el.__bugStream);
      return startStream(el);
    }
    el.__bugFile = true;
    el.__bugFileSrc = src;
    el.__bugFileOk = false;
    grabbed.push(el);
    // The name and description are read now, from the click, not after the
    // download, which for a long file can take longer than the click is trusted.
    var name = recentClickName() || labelFor(el) || nameFromUrl(src) || "clip";
    var description = pageDescription();
    var loop = !!el.loop;
    var duration = isFinite(el.duration) ? el.duration : 0;
    // Freesound's player plays a low-quality preview (24 kHz, 64 kbps). The
    // high-quality preview sits next to it, so that one is taken instead.
    var better = /freesound\.org/i.test(src) ? src.replace(/-lq\.(mp3|ogg)(?=$|[?#])/i, "-hq.$1") : src;
    var used = src;
    var load = startLoad(name);
    var options = load.signal ? { signal: load.signal } : undefined;
    var source = better !== src
      ? fetch(better, options).then(function (r) { if (r.ok) { used = better; return r; } return fetch(src, options); }).catch(function () { if (load.aborted()) throw new Error("stopped"); return fetch(src, options); })
      : fetch(src, options);
    source.then(function (response) {
      var mime = "";
      try { mime = response.headers.get("content-type") || ""; } catch (err) {}
      var low = String(mime).toLowerCase();
      if (low.indexOf("mpegurl") >= 0 || low.indexOf("dash") >= 0 || low.indexOf("text/") === 0)
        throw new Error("stream");
      return response.arrayBuffer().then(function (buf) {
        return { buf: buf, mime: mime };
      });
    }).then(function (got) {
      if (load.aborted()) throw new Error("stopped");
      endLoad(load);
      if (!got || !got.buf || got.buf.byteLength < 64) throw new Error("empty");
      if (got.buf.byteLength > 80 * 1024 * 1024) {
        bugSend({ op: "url", id: "u" + Date.now().toString(36), name: name, pageUrl: pageUrl(), pageTitle: pageTitle(), description: description, sourceUrl: src, loop: loop, frames: 0, sampleRate: 0, channels: 0, mime: got.mime || "" });
        return;
      }
      if (sendBytes({
        name: name,
        sourceUrl: used,
        loop: loop,
        mime: got.mime,
        description: description,
        sampleRate: 0,
        channels: 0,
        frames: duration > 0 ? Math.round(duration * 1000) : 0
      }, new Uint8Array(got.buf), "file")) {
        if (el.__bugFileSrc === src) el.__bugFileOk = true;
      } else {
        bugSend({ op: "info", message: "That sound is already in the list. Play the next one." });
      }
    }).catch(function () {
      endLoad(load);
      if (el.__bugFileSrc === src) {
        el.__bugFile = false;
        el.__bugFileOk = false;
        el.__bugFileSrc = "";
      }
      // Stopped from the app: nothing else is tried.
      if (load.aborted()) return;
      if (src.indexOf("blob:") === 0 || src.indexOf("http") !== 0) {
        startStream(el);
        return;
      }
      bugSend({ op: "url", id: "u" + Date.now().toString(36), name: name, pageUrl: pageUrl(), pageTitle: pageTitle(), description: description, sourceUrl: src, loop: loop, frames: 0, sampleRate: 0, channels: 0, mime: "" });
    });
    return true;
  }

  // Page downloads still running, by id, so the app can show them and Stop can abort them.
  var loads = {};

  function startLoad(name) {
    var id = "l" + Math.random().toString(36).slice(2) + Date.now().toString(36);
    var abort = typeof AbortController !== "undefined" ? new AbortController() : null;
    loads[id] = abort || true;
    bugSend({ op: "loading", id: id, name: name });
    return { id: id, signal: abort ? abort.signal : undefined, aborted: function () { return !!(abort && abort.signal.aborted); } };
  }

  function endLoad(load) {
    if (!loads[load.id]) return;
    delete loads[load.id];
    bugSend({ op: "loaded", id: load.id });
  }

  // The app's Stop button: every page download still running is dropped.
  window.__bugCancelGrabs = function () {
    for (var id in loads) {
      if (!loads.hasOwnProperty(id)) continue;
      var abort = loads[id];
      try { if (abort && abort !== true) abort.abort(); } catch (err) {}
      delete loads[id];
      bugSend({ op: "loaded", id: id });
    }
  };

  document.addEventListener("play", function (event) {
    var t = event.target;
    if (t && (t.tagName === "AUDIO" || t.tagName === "VIDEO")) {
      lastMedia = t;
      try { applyMediaLevel(t); captureMedia(t); } catch (err) {}
    }
  }, true);

  document.addEventListener("loadstart", function (event) {
    var t = event.target;
    if (!t || (t.tagName !== "AUDIO" && t.tagName !== "VIDEO")) return;
    var src = mediaSrc(t);
    if (t.__bugFile && src && src !== t.__bugFileSrc) t.__bugFile = false;
    try { captureMedia(t); } catch (err) {}
  }, true);

  // Pads and quick one-shots often start on the press, before click fires.
  // One press and its click are one gesture, so they share a clickGen.
  var lastGestureAt = 0;

  function noteGesture(target) {
    var now = Date.now();
    if (now - lastGestureAt > 700) clickGen += 1;
    lastGestureAt = now;
    lastClickAt = now;
    lastClickTarget = target || null;
    var el = target && target.closest ? target.closest("button, a, [role='button'], li, figure") : null;
    var label = textOf(el) || textOf(target) || rowTitle(target);
    // A press with no name of its own clears the last one, so a sound is never named after the one before.
    lastClickLabel = label && !isBoilerplate(label) ? label : "";
  }

  function typing(target) {
    if (!target) return false;
    var tag = String(target.tagName || "").toUpperCase();
    return tag === "INPUT" || tag === "TEXTAREA" || tag === "SELECT" || !!target.isContentEditable;
  }

  ["pointerdown", "mousedown", "touchstart"].forEach(function (type) {
    document.addEventListener(type, function (event) {
      try { noteGesture(event.target); } catch (err) {}
    }, true);
  });

  document.addEventListener("keydown", function (event) {
    if (event.repeat || typing(event.target)) return;
    try { noteGesture(event.target); } catch (err) {}
  }, true);

  document.addEventListener("click", function (event) {
    try { noteGesture(event.target); } catch (err) {}
  }, true);

)JS") + juce::String (R"JS(
  if (window.HTMLMediaElement && HTMLMediaElement.prototype.play) {
    var origMediaPlay = HTMLMediaElement.prototype.play;
    HTMLMediaElement.prototype.play = function () {
      var played = origMediaPlay.apply(this, arguments);
      try { applyMediaLevel(this); lastMedia = this; captureMedia(this); } catch (err) {}
      return played;
    };
  }

  if (window.AudioBufferSourceNode && AudioBufferSourceNode.prototype.start) {
    var origBufferStart = AudioBufferSourceNode.prototype.start;
    AudioBufferSourceNode.prototype.start = function () {
      var started = origBufferStart.apply(this, arguments);
      try {
        lastBufferNode = this;
        this.__bugLive = true;
        var self = this;
        this.addEventListener("ended", function () { self.__bugLive = false; });
        var offline = typeof OfflineAudioContext !== "undefined" && this.context instanceof OfflineAudioContext;
        if (userPlayed() && this.context && this.context.state !== "closed" && !offline)
          captureBufferNode(this);
      } catch (err) {}
      return started;
    };
  }

  function pushRec(interleaved, channels, rate) {
    if (!rec || !rec.on) return;
    for (var s = 0; s < streams.length; s++) {
      if (streams[s] && !streams[s].done) return;
    }
    if (!rec.started) {
      rec.started = true;
      rec.rate = rate;
      rec.channels = channels;
      rec.parts = [];
      rec.seq = 0;
      rec.pending = 0;
      rec.frames = 0;
      var name = (lastClickLabel && (Date.now() - lastClickAt) < 8000) ? lastClickLabel : "recording";
      bugSend({
        op: "begin",
        id: rec.id,
        format: "f32",
        name: name,
        pageUrl: pageUrl(),
        pageTitle: pageTitle(), description: pageDescription(),
        sourceUrl: "",
        sampleRate: rate,
        channels: channels,
        frames: 0,
        loop: false,
        mime: ""
      });
    }
    if (channels !== rec.channels || rate !== rec.rate) return;
    var frames = interleaved.length / channels;
    var userLimit = maxSeconds > 0 ? rec.rate * maxSeconds : 0;
    var limit = userLimit > 0 ? userLimit : rec.rate * 60 * 60;
    var room = limit - rec.frames;
    if (room <= 0) {
      if (userLimit > 0) endTapForLimit();
      else if (!rec.capped) {
        rec.capped = true;
        bugSend({ op: "info", message: "Recording reached one hour. Press Stop to keep it." });
      }
      return;
    }
    if (frames > room) {
      frames = Math.floor(room);
      if (frames <= 0) return;
      interleaved = interleaved.subarray(0, frames * channels);
    }
    rec.frames += frames;
    rec.parts.push(interleaved);
    rec.pending += frames;
    if (rec.pending >= rate * 0.5) {
      rec.pending = 0;
      flushRec();
    }
    if (userLimit > 0 && rec.frames >= userLimit) endTapForLimit();
  }

  function endTapForLimit() {
    if (!rec || rec.limitClosed) return;
    rec.limitClosed = true;
    rec.on = false;
    if (rec.started) {
      flushRec();
      bugSend({ op: "end", id: rec.id, count: rec.seq });
      bugSend({ op: "info", message: "Clip stopped at " + limitLabel() + "." });
    }
    releaseTaps();
  }

  // Pages wire their graph before Record is pressed. Remember each node that
  // feeds the speakers, mix those into one bus, and tap the bus when recording.
  var contexts = [];

  function trackContext(ctx) {
    if (!ctx || ctx.__bugTracked) return;
    ctx.__bugTracked = true;
    contexts.push(ctx);
    ctx.addEventListener("statechange", function () {
      if (armed && rec && rec.on && ctx.state === "running") {
        try { ensureTap(ctx); } catch (err) {}
      }
    });
  }

  function audible(buffer) {
    var nch = buffer.numberOfChannels || 1;
    var n = buffer.length;
    for (var c = 0; c < nch; c++) {
      var data = buffer.getChannelData(c);
      for (var i = 0; i < n; i += 8) {
        var s = data[i];
        if (s > 0.00002 || s < -0.00002) return true;
      }
    }
    return false;
  }

  function ensureTap(ctx) {
    if (!ctx || ctx.state !== "running" || ctx.__bugProc || !ctx.__bugBus) return;
    var proc = null;
    try { proc = ctx.createScriptProcessor(4096, 2, 2); }
    catch (err) {
      try { proc = ctx.createScriptProcessor(2048, 1, 1); }
      catch (err2) { return; }
    }
    proc.__bugTap = true;
    var rate = ctx.sampleRate || 48000;
    proc.onaudioprocess = function (ev) {
      try {
        if (rec && rec.on) {
          var input = ev.inputBuffer;
          if (rec.started || audible(input)) {
            var nch = input.numberOfChannels || 1;
            var n = input.length;
            var interleaved = new Float32Array(n * nch);
            for (var c = 0; c < nch; c++) {
              var data = input.getChannelData(c);
              for (var i = 0; i < n; i++) interleaved[i * nch + c] = data[i];
            }
            pushRec(interleaved, nch, rate);
          }
        }
      } catch (err) {}
      var out = ev.outputBuffer;
      for (var oc = 0; oc < out.numberOfChannels; oc++) out.getChannelData(oc).fill(0);
    };
    try {
      origConnect.call(ctx.__bugBus, proc);
      origConnect.call(proc, ctx.destination);
      ctx.__bugProc = proc;
    } catch (err) {
      try { proc.disconnect(); } catch (err2) {}
    }
  }

  function releaseTaps() {
    for (var i = 0; i < contexts.length; i++) {
      var ctx = contexts[i];
      var proc = ctx && ctx.__bugProc;
      if (!proc) continue;
      proc.onaudioprocess = null;
      try { proc.disconnect(); } catch (err) {}
      try { if (ctx.__bugBus) ctx.__bugBus.disconnect(proc); } catch (err2) {}
      ctx.__bugProc = null;
    }
  }

  function pageGainNow() {
    var gain = window.__bugPageGain;
    return typeof gain === "number" ? gain : 1;
  }

  // Players outside the document, and players that set their own volume after
  // play(), still go through writeMediaVolume. A media element pulled into an
  // AudioContext keeps its own volume so the capture bus stays at unity.
  function applyMediaLevel(el) {
    if (el) {
      rememberMedia(el);
      writeMediaVolume(el);
      try { reportOwn(); } catch (err) {}
      return;
    }
    var found = document.querySelectorAll("audio, video");
    for (var i = 0; i < found.length; i++) rememberMedia(found[i]);
    for (var j = 0; j < mediaSeen.length; j++) writeMediaVolume(mediaSeen[j]);
    try { reportOwn(); } catch (err2) {}
  }

  function hookMediaSource(Ctor) {
    if (!Ctor || !Ctor.prototype || Ctor.prototype.__bugMediaHook || !Ctor.prototype.createMediaElementSource) return;
    Ctor.prototype.__bugMediaHook = true;
    var origSource = Ctor.prototype.createMediaElementSource;
    Ctor.prototype.createMediaElementSource = function (el) {
      if (el) {
        el.__bugGraph = true;
        rememberMedia(el);
        writeMediaVolume(el);
        try { reportOwn(); } catch (err) {}
      }
      var node = origSource.apply(this, arguments);
      if (el) el.__bugSourceNode = node;
      return node;
    };
  }

  hookMediaSource(window.AudioContext);
  hookMediaSource(window.webkitAudioContext);

  function isSpeakerDest(dest) {
    return !!(dest && dest.context && dest === dest.context.destination);
  }

  function noteFanout(node, dest) {
    if (!node || node.__bugTap || node.__bugListen) return;
    if (!isSpeakerDest(dest)) return;
    var ctx = dest.context;
    if (typeof OfflineAudioContext !== "undefined" && ctx instanceof OfflineAudioContext) return;
    if (ctx.state === "closed") return;
    trackContext(ctx);
    if (!node.__bugOnBus) {
      var bus = ctx.__bugBus;
      if (!bus) {
        bus = ctx.createGain();
        bus.gain.value = 1;
        try {
          bus.channelCount = 2;
          bus.channelCountMode = "explicit";
          bus.channelInterpretation = "speakers";
        } catch (err) {}
        bus.__bugTap = true;
        ctx.__bugBus = bus;
      }
      origConnect.call(node, bus);
      node.__bugOnBus = true;
    }
    // Speakers go through one gain. Never also connect to the real destination,
    // or the unscaled path keeps playing at full level. The capture bus stays at unity.
    if (!node.__bugListening) {
      var listen = ensureListen(ctx);
      origConnect.call(node, listen);
      node.__bugListening = true;
      try { rememberEdge(node, listen); } catch (errE) {}
    }
    try { ctx.__bugSpeakerNode = node; } catch (errG) {}
    if (armed && rec && rec.on) ensureTap(ctx);
  }

  var origConnect = AudioNode.prototype.connect;
  AudioNode.prototype.connect = function (dest) {
    try {
      if (this && !this.__bugTap && !this.__bugListen && isSpeakerDest(dest)) {
        noteFanout(this, dest);
        if (this.__bugListening) return dest;
      }
    } catch (err) {}
    var passed = origConnect.apply(this, arguments);
    try { if (dest && dest.context) rememberEdge(this, dest); } catch (errE) {}
    return passed;
  };

  var origDisconnect = AudioNode.prototype.disconnect;
  AudioNode.prototype.disconnect = function () {
    var full = arguments.length === 0;
    var fromDestination = false;
    try {
      fromDestination = !full && arguments[0] && arguments[0].context && arguments[0] === arguments[0].context.destination;
    } catch (err) {}
    var result;
    try { result = origDisconnect.apply(this, arguments); }
    catch (err2) {
      if (!fromDestination) throw err2;
    }
    try {
      if ((full || fromDestination) && this.__bugListening && this.context && this.context.__bugListen) {
        this.__bugListening = false;
        try { origDisconnect.call(this, this.context.__bugListen); } catch (err3) {}
      }
      if (this.__bugOnBus && (full || typeof arguments[0] === "number" || (arguments[0] && arguments[0].__bugTap)))
        this.__bugOnBus = false;
      if (full) forgetEdge(this, null);
      else if (arguments[0] && arguments[0].context) forgetEdge(this, arguments[0]);
      if ((full || fromDestination) && this.context && this.context.__bugListen)
        forgetEdge(this, this.context.__bugListen);
    } catch (err4) {}
    return result;
  };

)JS") + juce::String (R"JS(
  var mediaSeen = [];
  var nativeVolume = null;
  try { nativeVolume = Object.getOwnPropertyDescriptor(HTMLMediaElement.prototype, "volume"); }
  catch (err) {}

  function rememberMedia(el) {
    if (!el || el.__bugSeen) return;
    el.__bugSeen = true;
    if (typeof el.__bugOwnVolume !== "number") {
      try { el.__bugOwnVolume = nativeVolume ? nativeVolume.get.call(el) : 1; }
      catch (err) { el.__bugOwnVolume = 1; }
    }
    mediaSeen.push(el);
  }

  function writeMediaVolume(el) {
    if (!el || !nativeVolume || !nativeVolume.set) return;
    var own = typeof el.__bugOwnVolume === "number" ? el.__bugOwnVolume : 1;
    var level = el.__bugGraph ? own : own * pageGainNow();
    if (!(level >= 0)) level = 0;
    if (level > 1) level = 1;
    try { nativeVolume.set.call(el, level); } catch (err) {}
  }

  var reportedOwn = -1;
  var reportedPlaying = false;
  var ownPending = false;
  var measuredSite = -1;
  var measuredAt = 0;
  var childGain = -1;
  var childAt = 0;
  var childPlay = false;

  function ownOf(el) {
    if (!el || el.__bugGraph) return null;
    if (typeof el.__bugOwnVolume !== "number") {
      try { rememberMedia(el); } catch (err) {}
    }
    if (el.muted) return 0;
    var v = typeof el.__bugOwnVolume === "number" ? el.__bugOwnVolume : 1;
    if (!(v >= 0)) v = 1;
    if (v > 1) v = 1;
    return v;
  }

  // The site's own player volume. A media element in a Web Audio graph does not
  // put that volume on the speakers, and the recording already includes the site gain.
  function currentOwn() {
    var measured = (typeof measuredSite === "number" && measuredSite >= 0) ? measuredSite : -1;
    var recent = measured >= 0 && (Date.now() - measuredAt) < 800;
    var liveGain = null;
    var liveGraph = false;
    var lastGain = null;
    if (lastMedia && lastMedia.__bugGraph && !lastMedia.paused && !lastMedia.ended)
      liveGraph = true;
    else if (lastMedia && !lastMedia.__bugGraph) {
      var last = ownOf(lastMedia);
      if (last !== null) {
        if (!lastMedia.paused && !lastMedia.ended) liveGain = last;
        else lastGain = last;
      }
    }
    var nodes = [];
    try {
      var found = document.querySelectorAll("audio, video");
      for (var i = 0; i < found.length; i++) nodes.push(found[i]);
    } catch (err) {}
    for (var j = 0; j < mediaSeen.length; j++) nodes.push(mediaSeen[j]);
    for (var n = 0; n < nodes.length; n++) {
      var el = nodes[n];
      if (!el || el === lastMedia) continue;
      var on = !el.paused && !el.ended;
      if (el.__bugGraph) {
        if (on) liveGraph = true;
        continue;
      }
      var v = ownOf(el);
      if (v === null) continue;
      if (on && liveGain === null) liveGain = v;
    }
    var plainPlaying = !!(lastMedia && !lastMedia.__bugGraph && !lastMedia.paused && !lastMedia.ended && liveGain !== null);
    var graphGain = -1;
    if (!plainPlaying && (liveGraph || (lastBufferNode && lastBufferNode.__bugLive))) {
      try { graphGain = graphSiteGain(); } catch (errG) { graphGain = -1; }
      if (!(graphGain >= 0)) {
        try { graphGain = speakerKnob(); } catch (errK) { graphGain = -1; }
      }
    }
    if (!plainPlaying && childPlay && childGain >= 0 && (Date.now() - childAt) < 1200) {
      if (!(graphGain >= 0) || childGain < graphGain) graphGain = childGain;
    }
    // The meter is the level between the dry source and the page-volume knob.
    // Use it only to pull a full reading down. A gain the graph already found stays.
    if (!plainPlaying && graphGain >= 0.98 && recent && measured < 1) graphGain = measured;
    if (graphGain >= 0) return { gain: graphGain > 1 ? 1 : graphGain, playing: true };
    if (!plainPlaying && recent && measured < 1) return { gain: measured, playing: true };
    if (liveGain !== null) return { gain: liveGain, playing: true };
    // A graph player is quieter than the dry file. Do not pretend its gain is 1.
    if (liveGraph) return null;
    if (lastGain !== null) return { gain: lastGain, playing: false };
    return null;
  }

  function reportOwn() {
    if (ownPending) return;
    ownPending = true;
    var send = function () {
      ownPending = false;
      var info = null;
      try { info = currentOwn(); } catch (err) { info = null; }
      if (!info) return;
      var gain = info.gain;
      var playing = !!info.playing;
      if (Math.abs(gain - reportedOwn) < 0.0005 && playing === reportedPlaying) return;
      reportedOwn = gain;
      reportedPlaying = playing;
      try {
        if (window.parent && window.parent !== window)
          window.parent.postMessage({ __bugOwn: gain, __bugPlay: playing }, "*");
      } catch (errUp) {}
      bugSend({ op: "own", gain: Math.round(gain * 1000) / 1000, playing: playing });
    };
    if (window.requestAnimationFrame) requestAnimationFrame(send);
    else setTimeout(send, 16);
  }
  window.__bugReportOwn = reportOwn;

  window.addEventListener("message", function (ev) {
    var data = ev.data;
    if (!data || typeof data.__bugOwn !== "number") return;
    if (!(data.__bugOwn >= 0 && data.__bugOwn <= 1)) return;
    childGain = data.__bugOwn;
    childPlay = !!data.__bugPlay;
    childAt = Date.now();
    try { reportOwn(); } catch (err) {}
  });

  document.addEventListener("volumechange", function (event) {
    var t = event.target;
    if (!t || (t.tagName !== "AUDIO" && t.tagName !== "VIDEO")) return;
    try { reportOwn(); } catch (err) {}
  }, true);
  document.addEventListener("DOMContentLoaded", function () { try { reportOwn(); } catch (err) {} });
  window.addEventListener("load", function () { try { reportOwn(); } catch (err) {} });
  setTimeout(function () { try { reportOwn(); } catch (err) {} }, 0);
  setTimeout(function () { try { reportOwn(); } catch (err) {} }, 400);

  var edges = null;
  try { edges = new WeakMap(); } catch (errMap) { edges = null; }

  function rememberEdge(from, to) {
    if (!edges || !from || !to || from === to) return;
    var list = edges.get(from);
    if (!list) { list = []; edges.set(from, list); }
    for (var i = 0; i < list.length; i++) if (list[i] === to) return;
    if (list.length > 16) list.shift();
    list.push(to);
  }

  function forgetEdge(from, to) {
    if (!edges || !from) return;
    if (!to) { edges.set(from, []); return; }
    var list = edges.get(from);
    if (!list) return;
    for (var i = list.length - 1; i >= 0; i--) if (list[i] === to) list.splice(i, 1);
  }

  function gainOf(node) {
    try {
      if (!(typeof GainNode !== "undefined" && node instanceof GainNode) || !node.gain) return -1;
      var param = node.gain;
      var intent = param.__bugIntent;
      var raw = param.value;
      var g = (typeof intent === "number" && intent >= 0) ? intent : raw;
      if (typeof g !== "number" || !(g >= 0)) return -1;
      return g;
    } catch (err) { return -1; }
  }

  function nodeMul(node) {
    var g = gainOf(node);
    if (!(g >= 0)) return 1;
    return g > 8 ? 8 : g;
  }

  function siteGainFrom(node) {
    if (!node || !edges) return -1;
    var seen = [];
    function walk(n, depth) {
      if (!n || depth > 10) return -1;
      for (var s = 0; s < seen.length; s++) if (seen[s] === n) return -1;
      if (n.__bugListen) return 1;
      if (n.__bugTap) return -1;
      try { if (n.context && n === n.context.destination) return 1; } catch (err) {}
      var outs = edges.get(n);
      if (!outs || !outs.length) return -1;
      seen.push(n);
      var mul = nodeMul(n);
      var downBest = -1;
      for (var o = 0; o < outs.length; o++) {
        var down = walk(outs[o], depth + 1);
        if (down >= 0 && down > downBest) downBest = down;
      }
      seen.pop();
      if (!(downBest >= 0)) return -1;
      return mul * downBest;
    }
    var out = walk(node, 0);
    if (!(out >= 0)) return -1;
    return out > 1 ? 1 : out;
  }

  function graphSiteGain() {
    var node = null;
    if (lastMedia && lastMedia.__bugGraph && lastMedia.__bugSourceNode && !lastMedia.paused && !lastMedia.ended)
      node = lastMedia.__bugSourceNode;
    if (!node && lastBufferNode && lastBufferNode.__bugLive) node = lastBufferNode;
    if (!node) {
      for (var j = 0; j < mediaSeen.length; j++) {
        var el = mediaSeen[j];
        if (!el || !el.__bugGraph || !el.__bugSourceNode || el.paused || el.ended) continue;
        node = el.__bugSourceNode;
        break;
      }
    }
    if (!node) return -1;
    try {
      if (!node.context || node.context.state === "closed") return -1;
      if (typeof OfflineAudioContext !== "undefined" && node.context instanceof OfflineAudioContext) return -1;
    } catch (err) { return -1; }
    return siteGainFrom(node);
  }

  function speakerKnob() {
    var best = -1;
    for (var i = 0; i < contexts.length; i++) {
      var ctx = contexts[i];
      if (!ctx || ctx.state === "closed") continue;
      if (typeof OfflineAudioContext !== "undefined" && ctx instanceof OfflineAudioContext) continue;
      var node = ctx.__bugSpeakerNode || ctx.__bugSpeakerGain;
      if (!node || node.__bugListen || node.__bugTap) continue;
      var g = gainOf(node);
      if (!(g >= 0)) continue;
      if (g > 1) g = 1;
      best = g;
    }
    return best;
  }

  function hookAudioParam() {
    var proto = window.AudioParam && AudioParam.prototype;
    if (!proto || proto.__bugHook) return;
    proto.__bugHook = true;
    var note = function (param, value) {
      var n = Number(value);
      if (!(n >= 0) || !param || param.defaultValue !== 1 || !(param.minValue < 0)) return;
      if (n > 8) n = 8;
      if (param.__bugIntent === n) return;
      param.__bugIntent = n;
      try { reportOwn(); } catch (err) {}
    };
    try {
      var desc = Object.getOwnPropertyDescriptor(proto, "value");
      if (desc && desc.set && desc.get) {
        Object.defineProperty(proto, "value", {
          configurable: true,
          enumerable: desc.enumerable,
          get: function () { return desc.get.call(this); },
          set: function (v) { note(this, v); return desc.set.call(this, v); }
        });
      }
    } catch (errHook) {}
    var names = ["setValueAtTime", "linearRampToValueAtTime", "exponentialRampToValueAtTime", "setTargetAtTime"];
    for (var ni = 0; ni < names.length; ni++) {
      (function (name) {
        var orig = proto[name];
        if (typeof orig !== "function") return;
        proto[name] = function (value) {
          note(this, value);
          return orig.apply(this, arguments);
        };
      })(names[ni]);
    }
  }

  var meterFrame = null;
  var meterDry = null;
  var meterHold = -1;
  var meterSame = 0;

  function rmsOf(analyser) {
    if (!analyser) return -1;
    if (!meterFrame || meterFrame.length !== analyser.fftSize) meterFrame = new Float32Array(analyser.fftSize);
    try { analyser.getFloatTimeDomainData(meterFrame); } catch (err) { return -1; }
    var energy = 0;
    var count = 0;
    for (var i = 0; i < meterFrame.length; i += 4) {
      var s = meterFrame[i];
      energy += s * s;
      count += 1;
    }
    if (!(count > 0)) return -1;
    return Math.sqrt(energy / count);
  }

  function pullAnalyser(ctx, node, key) {
    if (!ctx || !node) return null;
    if (node[key]) return node[key];
    try {
      var analyser = ctx.createAnalyser();
      analyser.fftSize = 2048;
      analyser.smoothingTimeConstant = 0;
      analyser.__bugTap = true;
      var sink = ctx.__bugSink;
      if (!sink) {
        sink = ctx.createGain();
        sink.gain.value = 0;
        sink.__bugTap = true;
        ctx.__bugSink = sink;
        origConnect.call(sink, ctx.destination);
      }
      origConnect.call(node, analyser);
      origConnect.call(analyser, sink);
      node[key] = analyser;
      return analyser;
    } catch (err) { return null; }
  }

  function sampleMeter() {
    var ctx = null;
    var dryNode = null;
    var wetNode = null;
    if (lastBufferNode && lastBufferNode.__bugLive && lastBufferNode.context && lastBufferNode.context.state === "running") {
      ctx = lastBufferNode.context;
      dryNode = lastBufferNode;
      wetNode = ctx.__bugSpeakerNode || ctx.__bugSpeakerGain;
    }
    if ((!dryNode || !wetNode) && lastMedia && lastMedia.__bugSourceNode && !lastMedia.paused && !lastMedia.ended) {
      var mediaCtx = lastMedia.__bugSourceNode.context;
      if (mediaCtx && mediaCtx.state === "running") {
        ctx = mediaCtx;
        dryNode = lastMedia.__bugSourceNode;
        wetNode = ctx.__bugSpeakerNode || ctx.__bugSpeakerGain;
      }
    }
    if (!ctx || !dryNode || !wetNode || dryNode === wetNode) return;
    if (typeof OfflineAudioContext !== "undefined" && ctx instanceof OfflineAudioContext) return;
    if (meterDry !== dryNode) {
      meterDry = dryNode;
      meterHold = -1;
      meterSame = 0;
      measuredSite = -1;
    }
    var dryLevel = rmsOf(pullAnalyser(ctx, dryNode, "__bugDryA"));
    var wetLevel = rmsOf(pullAnalyser(ctx, wetNode, "__bugWetA"));
    if (!(dryLevel > 0.02) || !(wetLevel > 0.001)) { meterSame = 0; return; }
    var ratio = wetLevel / dryLevel;
    if (!(ratio > 0.02)) { meterSame = 0; return; }
    if (ratio > 1) ratio = 1;
    if (meterHold >= 0 && Math.abs(ratio - meterHold) <= Math.max(0.04, meterHold * 0.18)) meterSame += 1;
    else meterSame = 1;
    meterHold = ratio;
    if (meterSame < 3) return;
    if (ratio >= 0.98) { measuredSite = -1; return; }
    measuredSite = ratio;
    measuredAt = Date.now();
  }

  hookAudioParam();
  setInterval(function () {
    try { sampleMeter(); } catch (err) {}
    try { reportOwn(); } catch (err2) {}
  }, 200);

)JS") + juce::String (R"JS(
  function setListenGain(listen, value) {
    if (!listen) return;
    var gain = value;
    if (!(gain >= 0)) gain = 1;
    if (gain > 1) gain = 1;
    try {
      var now = listen.context.currentTime || 0;
      listen.gain.cancelScheduledValues(now);
      listen.gain.setValueAtTime(gain, now);
    } catch (err) {
      try { listen.gain.value = gain; } catch (err2) {}
    }
  }

  function ensureListen(ctx) {
    var listen = ctx.__bugListen;
    if (listen) return listen;
    listen = ctx.createGain();
    listen.__bugListen = true;
    ctx.__bugListen = listen;
    setListenGain(listen, pageGainNow());
    origConnect.call(listen, ctx.destination);
    return listen;
  }

  if (nativeVolume && nativeVolume.get && nativeVolume.set && window.HTMLMediaElement) {
    try {
      Object.defineProperty(HTMLMediaElement.prototype, "volume", {
        configurable: true,
        enumerable: !!nativeVolume.enumerable,
        get: function () {
          return typeof this.__bugOwnVolume === "number" ? this.__bugOwnVolume : nativeVolume.get.call(this);
        },
        set: function (value) {
          var n = Number(value);
          if (!(n >= 0)) n = 1;
          if (n > 1) n = 1;
          this.__bugOwnVolume = n;
          rememberMedia(this);
          writeMediaVolume(this);
          try { reportOwn(); } catch (err) {}
        }
      });
    } catch (err) {}
  }

  var nativeMuted = null;
  try { nativeMuted = Object.getOwnPropertyDescriptor(HTMLMediaElement.prototype, "muted"); }
  catch (err) {}
  if (nativeMuted && nativeMuted.get && nativeMuted.set && window.HTMLMediaElement) {
    try {
      Object.defineProperty(HTMLMediaElement.prototype, "muted", {
        configurable: true,
        enumerable: !!nativeMuted.enumerable,
        get: function () {
          return nativeMuted.get.call(this);
        },
        set: function (value) {
          try { nativeMuted.set.call(this, !!value); } catch (err) {}
          try { reportOwn(); } catch (err2) {}
        }
      });
    } catch (err) {}
  }

  if (window.Audio) {
    var OrigAudio = window.Audio;
    var WrappedAudio = function (src) {
      var el = src === undefined ? new OrigAudio() : new OrigAudio(src);
      rememberMedia(el);
      writeMediaVolume(el);
      try { reportOwn(); } catch (err) {}
      return el;
    };
    WrappedAudio.prototype = OrigAudio.prototype;
    window.Audio = WrappedAudio;
  }

  window.__bugSetPageVolume = function (value, muted) {
    var level = Number(value);
    if (!(level >= 0)) level = 1;
    if (level > 1) level = 1;
    var silent = !!muted || level <= 0.0001;
    window.__bugPageLevel = level;
    window.__bugPageMuted = !!muted;
    window.__bugPageGain = silent ? 0 : level;
    for (var i = 0; i < contexts.length; i++) {
      var ctx = contexts[i];
      if (!ctx || !ctx.__bugListen) continue;
      setListenGain(ctx.__bugListen, window.__bugPageGain);
    }
    try { applyMediaLevel(); } catch (err) {}
    var frames = document.querySelectorAll("iframe");
    for (var f = 0; f < frames.length; f++) {
      try {
        var child = frames[f].contentWindow;
        if (child && child.__bugSetPageVolume && child !== window)
          child.__bugSetPageVolume(value, muted);
      } catch (err2) {}
    }
  };

  window.__bugSetMaxSeconds = function (seconds) {
    var n = Number(seconds);
    maxSeconds = n > 0 ? n : 0;
  };

  window.__bugSetRecord = function (on, id) {
    if (!on) {
      armed = false;
      var current = rec;
      if (current) current.on = false;
      var streamHeard = false;
      for (var s = 0; s < streams.length; s++) if (streams[s] && streams[s].started) streamHeard = true;
      finishStreams();
      clearGrabbed();
      if (current && current.started && !current.limitClosed) {
        flushRec();
        bugSend({ op: "end", id: current.id, count: current.seq });
      } else if (!streamHeard && !(current && current.started)) {
        bugSend({ op: "info", message: openedStream
          ? "That player did not send any audio."
          : "Record stopped. Nothing came through. Press Record, then play the sound." });
      }
      rec = null;
      releaseTaps();
      return;
    }
    finishStreams();
    clearGrabbed();
    openedStream = false;
    armed = true;
    rec = { on: true, id: id, started: false, parts: [], seq: 0, pending: 0, frames: 0 };
    for (var i = 0; i < contexts.length; i++) {
      try { ensureTap(contexts[i]); } catch (err) {}
    }
    bugSend({ op: "info", message: "Recording. Play the sound you want, then pause it or press Stop." });
  };

  window.__bugStop = function (id) {
    if (!id) return;
    if (rec && rec.id === id) {
      window.__bugSetRecord(false, "");
      return;
    }
    for (var i = streams.length - 1; i >= 0; i--) {
      if (streams[i] && streams[i].id === id) finishStream(streams[i]);
    }
  };

  var streams = [];
  var openedStream = false;
  var grabbed = [];

  function clearGrabbed() {
    for (var i = 0; i < grabbed.length; i++) grabbed[i].__bugFile = false;
    grabbed = [];
  }

  function flushCap(cap) {
    if (!cap || !cap.parts || !cap.parts.length) return;
    var total = 0;
    for (var i = 0; i < cap.parts.length; i++) total += cap.parts[i].length;
    var merged = new Float32Array(total);
    var offset = 0;
    for (var j = 0; j < cap.parts.length; j++) {
      merged.set(cap.parts[j], offset);
      offset += cap.parts[j].length;
    }
    cap.parts = [];
    var bytes = new Uint8Array(merged.buffer);
    var chunkSize = 24 * 1024;
    for (var p = 0; p < bytes.length; p += chunkSize) {
      var slice = bytes.subarray(p, Math.min(bytes.length, p + chunkSize));
      bugSend({ op: "chunk", id: cap.id, seq: cap.seq, b64: b64FromBytes(slice) });
      cap.seq += 1;
    }
  }

  function flushRec() {
    flushCap(rec);
  }

  function pushCap(cap, input) {
    var nch = input.numberOfChannels || 1;
    var n = input.length;
    var rate = cap.rate || 48000;
    if (!cap.started) {
      cap.started = true;
      cap.channels = nch;
      cap.parts = [];
      cap.seq = 0;
      cap.pending = 0;
      cap.frames = 0;
      bugSend({
        op: "begin", id: cap.id, format: "f32", name: cap.name || "clip",
        pageUrl: pageUrl(), pageTitle: pageTitle(), description: pageDescription(), sourceUrl: "",
        sampleRate: rate, channels: nch, frames: 0, loop: !!cap.loop, mime: ""
      });
    }
    if (nch !== cap.channels) return;
    var userLimit = maxSeconds > 0 ? rate * maxSeconds : 0;
    var limit = userLimit > 0 ? userLimit : rate * 60 * 30;
    var room = limit - cap.frames;
    if (room <= 0) {
      if (!cap.capped) {
        cap.capped = true;
        bugSend({ op: "info", message: userLimit > 0 ? ("Clip stopped at " + limitLabel() + ".") : "That clip reached 30 minutes and was stopped." });
        finishStream(cap);
      }
      return;
    }
    var use = n < room ? n : Math.floor(room);
    if (use <= 0) return;
    var interleaved = new Float32Array(use * nch);
    for (var c = 0; c < nch; c++) {
      var data = input.getChannelData(c);
      for (var i = 0; i < use; i++) interleaved[i * nch + c] = data[i];
    }
    cap.frames += use;
    cap.parts.push(interleaved);
    cap.pending += use;
    if (cap.pending >= rate * 0.5) {
      cap.pending = 0;
      flushCap(cap);
    }
    if (cap.frames >= limit) {
      cap.capped = true;
      bugSend({ op: "info", message: userLimit > 0 ? ("Clip stopped at " + limitLabel() + ".") : "That clip reached 30 minutes and was stopped." });
      finishStream(cap);
    }
  }

  function finishStream(cap) {
    if (!cap || cap.done) return;
    cap.done = true;
    if (cap.timer) { clearTimeout(cap.timer); cap.timer = 0; }
    if (cap.retry) { clearInterval(cap.retry); cap.retry = 0; }
    if (cap.proc) {
      cap.proc.onaudioprocess = null;
      try { cap.proc.disconnect(); } catch (err) {}
    }
    try { if (cap.ctx && cap.ctx !== captureCtx && cap.ctx.close) cap.ctx.close(); } catch (err2) {}
    if (cap.el) cap.el.__bugStream = null;
    if (cap.started) {
      flushCap(cap);
      bugSend({ op: "end", id: cap.id, count: cap.seq });
    }
    for (var i = streams.length - 1; i >= 0; i--) if (streams[i] === cap) streams.splice(i, 1);
  }

  function finishStreams() {
    var open = streams.slice();
    for (var i = 0; i < open.length; i++) finishStream(open[i]);
  }

  var captureCtx = null;

  function captureAudioContext() {
    try {
      if (!captureCtx || captureCtx.state === "closed")
        captureCtx = new AudioContext();
      if (captureCtx.state === "suspended") captureCtx.resume();
      return captureCtx;
    } catch (err) {
      return null;
    }
  }

  function startStream(el) {
    if (!el) return false;
    var src = mediaSrc(el);
    if (el.__bugStream) {
      if (el.__bugStream.click === clickGen && (!src || el.__bugStream.src === src)) return false;
      finishStream(el.__bugStream);
    }
    var stream = null;
    try { stream = el.captureStream ? el.captureStream() : null; }
    catch (err) { stream = null; }
    var ctx = captureAudioContext();
    if (!stream || !ctx) {
      bugSend({ op: "info", message: "This player could not be captured." });
      return false;
    }
    openedStream = true;
    var proc = null;
    try { proc = ctx.createScriptProcessor(4096, 2, 2); }
    catch (err2) {
      try { proc = ctx.createScriptProcessor(2048, 1, 1); }
      catch (err3) {
        bugSend({ op: "info", message: "This player could not be captured." });
        return false;
      }
    }
    proc.__bugTap = true;
    var cap = {
      id: "play-" + Date.now().toString(36),
      el: el, src: src, ctx: ctx, click: clickGen, proc: proc, started: false, done: false, connected: false,
      parts: [], seq: 0, pending: 0, frames: 0, rate: ctx.sampleRate || 48000,
      channels: 0, name: recentClickName() || labelFor(el) || "clip", loop: !!el.loop,
      timer: 0, retry: 0
    };
    el.__bugStream = cap;
    streams.push(cap);
    proc.onaudioprocess = function (ev) {
      try {
        if (!cap.done) {
          var input = ev.inputBuffer;
          if (cap.started || audible(input)) pushCap(cap, input);
        }
      } catch (err) {}
      var out = ev.outputBuffer;
      for (var oc = 0; oc < out.numberOfChannels; oc++) out.getChannelData(oc).fill(0);
    };
    var connect = function () {
      if (cap.done || cap.connected) return true;
      try {
        var source = ctx.createMediaStreamSource(stream);
        source.connect(proc);
        proc.connect(ctx.destination);
        cap.connected = true;
        if (ctx.state === "suspended") ctx.resume();
        return true;
      } catch (err) { return false; }
    };
    if (!connect()) {
      var tries = 0;
      cap.retry = setInterval(function () {
        tries += 1;
        if (connect() || cap.done || tries > 25) {
          clearInterval(cap.retry);
          cap.retry = 0;
        }
      }, 200);
    }
    el.addEventListener("pause", function () {
      if (cap.done) return;
      if (cap.timer) clearTimeout(cap.timer);
      cap.timer = setTimeout(function () {
        cap.timer = 0;
        if (!cap.done && (el.paused || el.ended)) finishStream(cap);
      }, 350);
    });
    el.addEventListener("ended", function () { finishStream(cap); });
    el.addEventListener("emptied", function () { finishStream(cap); });
    return true;
  }

  // The app's Download button asks the page for its description this way.
  window.__bugDescription = function () { return pageDescription(); };

  window.__bugRefreshList = function () {
    var nodes = document.querySelectorAll("audio, video");
    var playing = null;
    for (var i = 0; i < nodes.length; i++) {
      var el = nodes[i];
      if (!mediaSrc(el) || el.paused || el.ended) continue;
      playing = el;
    }
    var target = playing || lastMedia;
    if (target && mediaSrc(target)) {
      var again = mediaSrc(target);
      var reused = again.indexOf("mediasource:") === 0 || again.indexOf("blob:") === 0;
      if (!reused && target.__bugFileOk && target.__bugFileSrc === again) {
        bugSend({ op: "info", message: "That sound is already in the list. Play the next one." });
        return "have";
      }
      target.__bugFile = false;
      target.__bugFileSrc = "";
      target.__bugFileOk = false;
      var started = false;
      try { started = captureMedia(target, true); } catch (err) {}
      if (!started) {
        bugSend({ op: "info", message: "Play that sound again and it will be added." });
        return "idle";
      }
      bugSend({ op: "info", message: "Pulling the sound into the list." });
      return "ok";
    }
    if (lastBufferNode && lastBufferNode.buffer) {
      var sent = false;
      try { sent = captureBufferNode(lastBufferNode); } catch (err2) {}
      if (!sent) {
        bugSend({ op: "info", message: "That sound is already in the list. Play the next one." });
        return "have";
      }
      bugSend({ op: "info", message: "Pulling the sound into the list." });
      return "ok";
    }
    bugSend({ op: "info", message: "Nothing is playing. Play the missing sound and it will be added." });
    return "idle";
  };
})();
)JS");
}
